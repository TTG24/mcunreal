// MCRealmsClient.cpp, see MCRealmsClient.h. RC = RealmsClient.java.
#include "Net/MCRealmsClient.h"
#include "Net/MCProtocol.h"
#include "Containers/Queue.h"
#include "Dom/JsonObject.h"
#include "Gui/MCTooltip.h" // MCLang
#include "MCUnreal.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Net/MCAccount.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

// ---- texts ----
FString MCRealms_Args(const FString& S, const TArray<FString>& Args)
{
	FString R; int32 Next = 0; for (int32 i = 0; i < S.Len(); ++i)
	{
		if (S[i] != '%' || i + 1 >= S.Len()) { R += S[i]; continue; } if (S[i + 1] == '%') { R += '%'; ++i; continue; }
		int32 j = i + 1, N = 0; while (j < S.Len() && FChar::IsDigit(S[j])) N = N * 10 + (S[j++] - '0'); int32 At = -1;
		if (j < S.Len() && j > i + 1 && S[j] == '$') { At = N - 1; ++j; } else j = i + 1;
		if (j < S.Len() && (S[j] == 's' || S[j] == 'd')) { if (At < 0) At = Next++; if (Args.IsValidIndex(At)) R += Args[At]; i = j; } else R += S[i];
	}
	return R;
}
FString MCRealms_Text(const TCHAR* Key, const TArray<FString>& Args) { const FString S = MCLang(Key); return Args.Num() || S.Contains(TEXT("%%")) ? MCRealms_Args(S, Args) : S; }
bool MCRealms_HasKey(const FString& Key) { return MCLang(*Key) != Key; }

// ---- RealmsError ----
FMCRealmsError FMCRealmsError::Custom(int32 InCode, const TCHAR* InKey, const TArray<FString>& InArgs) { FMCRealmsError E; E.HttpCode = InCode; E.Key = InKey; E.Args = InArgs; return E; }
FMCRealmsError FMCRealmsError::Html(int32 InCode, const FString& P) { FMCRealmsError E; E.HttpCode = InCode; const int32 S = P.Find(TEXT("<body>"), ESearchCase::CaseSensitive), N = P.Find(TEXT("</body>"), ESearchCase::CaseSensitive); if (S >= 0 && N > S) { E.bMessage = true; E.Message = P.Mid(S + 6, N - S - 6).TrimStartAndEnd(); } return E; }
static TSharedPtr<FJsonObject> MCRealmsJson_Object(const FString& Text) { TSharedPtr<FJsonObject> O; if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), O)) O = nullptr; return O; }
static TSharedPtr<FJsonValue> MCRealmsJson_Value(const FString& Text) { TSharedPtr<FJsonValue> V; if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), V)) V = nullptr; return V; }
// JsonUtils: a missing or null property gives the default
static TSharedPtr<FJsonValue> MCRealmsJson_Get(const FJsonObject& O, const TCHAR* K) { const TSharedPtr<FJsonValue> V = O.TryGetField(K); return V && V->Type != EJson::Null && V->Type != EJson::None ? V : nullptr; }
static bool MCRealmsJson_Str(const FJsonObject& O, const TCHAR* K, FString& Out) { const TSharedPtr<FJsonValue> V = MCRealmsJson_Get(O, K); FString S; if (!V || !V->TryGetString(S)) return false; Out = S; return true; }
static FString MCRealmsJson_Str(const FJsonObject& O, const TCHAR* K) { FString S; MCRealmsJson_Str(O, K, S); return S; }
static int64 MCRealmsJson_Long(const FJsonObject& O, const TCHAR* K, int64 Def) { const TSharedPtr<FJsonValue> V = MCRealmsJson_Get(O, K); if (!V) return Def; if (V->Type == EJson::String) return FCString::Atoi64(*V->AsString()); int64 N = Def; return V->TryGetNumber(N) ? N : Def; }
static bool MCRealmsJson_Bool(const FJsonObject& O, const TCHAR* K, bool Def) { const TSharedPtr<FJsonValue> V = MCRealmsJson_Get(O, K); if (!V) return Def; if (V->Type == EJson::String) return V->AsString().Equals(TEXT("true"), ESearchCase::IgnoreCase); bool B = Def; return V->TryGetBool(B) ? B : Def; }
static bool MCRealmsJson_Id(const FJsonObject& O, const TCHAR* K, FGuid& Out) { FString S; return MCRealmsJson_Str(O, K, S) && FGuid::Parse(S, Out); }
static FString MCRealms_Undashed(const FGuid& Id) { return Id.ToString(EGuidFormats::Digits).ToLower(); }

FMCRealmsError FMCRealmsError::Parse(int32 InHttp, const FString& P)
{
	if (InHttp == 429) return Custom(429, TEXT("mco.errorMessage.serviceBusy")); FMCRealmsError E; E.HttpCode = InHttp; if (P.IsEmpty()) return E;
	if (const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(P)) { E.bReason = MCRealmsJson_Str(*O, TEXT("reason"), E.Reason); E.bMessage = MCRealmsJson_Str(*O, TEXT("errorMsg"), E.Message); const int32 C = (int32)MCRealmsJson_Long(*O, TEXT("errorCode"), -1); if (E.bMessage || E.bReason || C != -1) { E.Kind = EKind::Json; E.Code = C != -1 ? C : InHttp; return E; } }
	E.Kind = EKind::Raw; E.bMessage = true; E.Message = P; return E;
}
FString FMCRealmsError::ErrorMessage() const
{
	if (Kind == EKind::Json) { const FString C = FString::Printf(TEXT("mco.errorMessage.%d"), Code), R = TEXT("mco.errorReason.") + Reason; if (MCRealms_HasKey(C)) return MCLang(*C); if (bReason && MCRealms_HasKey(R)) return MCLang(*R); }
	else if (!Key.IsEmpty()) return MCRealms_Text(*Key, Args); return bMessage ? Message : MCLang(TEXT("mco.errorMessage.noDetails"));
}
FString FMCRealmsError::LogMessage() const
{
	switch (Kind)
	{
	case EKind::Authentication: return FString::Printf(TEXT("Realms authentication error with message '%s'"), *Message);
	case EKind::Json: return FString::Printf(TEXT("Realms service error (%d/%d/%s) with message '%s'"), HttpCode, Code, *Reason, *Message);
	case EKind::Raw: return FString::Printf(TEXT("Realms service error (%d) with raw payload '%s'"), HttpCode, *Message.Left(400));
	default: return Key.IsEmpty() && !bMessage ? FString::Printf(TEXT("Realms service error (%d) with no payload"), HttpCode) : FString::Printf(TEXT("Realms service error (%d) with message '%s'"), HttpCode, *ErrorMessage());
	}
}

// ---- dto ----
static const TCHAR* const GMCRealmsTypes[] = { TEXT("NORMAL"), TEXT("MINIGAME"), TEXT("ADVENTUREMAP"), TEXT("EXPERIENCE"), TEXT("INSPIRATION"), TEXT("UNKNOWN") };
static const TCHAR* const GMCRealmsTypeKeys[] = { TEXT("normal"), TEXT("minigame"), TEXT("adventureMap"), TEXT("experience"), TEXT("inspiration"), TEXT("unknown") };
static const TCHAR* const GMCRealmsCompats[] = { TEXT("UNVERIFIABLE"), TEXT("INCOMPATIBLE"), TEXT("RELEASE_TYPE_INCOMPATIBLE"), TEXT("NEEDS_DOWNGRADE"), TEXT("NEEDS_UPGRADE"), TEXT("COMPATIBLE") };
const TCHAR* MCRealms_Name(EMCRealmsWorldType T) { return GMCRealmsTypes[(int32)T]; }
const TCHAR* MCRealms_Name(EMCRealmsCompat C) { return GMCRealmsCompats[(int32)C]; }
FString MCRealms_WorldTypeText(EMCRealmsWorldType T) { return MCLang(*(FString(TEXT("mco.backup.entry.worldType.")) + GMCRealmsTypeKeys[(int32)T])); }
static int32 MCRealms_Index(TConstArrayView<const TCHAR*> Names, const FString& S, int32 Def) { for (int32 i = 0; i < Names.Num(); ++i) if (S.Equals(Names[i], ESearchCase::CaseSensitive)) return i; return Def; }

FString FMCRealmsOptions::DefaultSlotName(int32 Slot) { return MCRealms_Text(TEXT("mco.configure.world.slot"), { FString::FromInt(Slot) }); }
FString FMCRealmsOptions::GetSlotName(int32 Slot) const { return !SlotName.TrimStartAndEnd().IsEmpty() ? SlotName : bEmpty ? MCLang(TEXT("mco.configure.world.slot.empty")) : DefaultSlotName(Slot); }
FMCRealmsOptions FMCRealmsOptions::Copy() const { FMCRealmsOptions O = *this; O.bEmpty = false; O.TemplateId = -1; O.TemplateImage.Reset(); O.bTemplateImage = false; return O; }
FMCRealmsSettings FMCRealmsSlot::Hardcore(bool b) { FMCRealmsSettings S; S.Emplace(TEXT("hardcore"), b ? TEXT("true") : TEXT("false")); return S; }
static bool MCRealms_IsHardcore(const FMCRealmsSettings& Settings) { for (const TPair<FString, FString>& S : Settings) if (S.Key == TEXT("hardcore")) return S.Value.Equals(TEXT("true"), ESearchCase::IgnoreCase); return false; }
bool FMCRealmsSlot::IsHardcore() const { return MCRealms_IsHardcore(Settings); }
FMCRealmsSlot FMCRealmsSlot::Defaults(int32 Slot) { FMCRealmsSlot S; S.SlotId = Slot; S.Options.bEmpty = true; S.Settings = Hardcore(false); return S; }

static const FMCRealmsRegion GMCRealmsRegions[] = {
	{ TEXT("AUSTRALIA_EAST"), TEXT("AustraliaEast"), TEXT("realms.configuration.region.australia_east") }, { TEXT("AUSTRALIA_SOUTHEAST"), TEXT("AustraliaSoutheast"), TEXT("realms.configuration.region.australia_southeast") },
	{ TEXT("BRAZIL_SOUTH"), TEXT("BrazilSouth"), TEXT("realms.configuration.region.brazil_south") }, { TEXT("CANADA_CENTRAL"), TEXT("CanadaCentral"), TEXT("realms.configuration.region.canada_central") },
	{ TEXT("CENTRAL_INDIA"), TEXT("CentralIndia"), TEXT("realms.configuration.region.central_india") }, { TEXT("CENTRAL_US"), TEXT("CentralUs"), TEXT("realms.configuration.region.central_us") },
	{ TEXT("EAST_ASIA"), TEXT("EastAsia"), TEXT("realms.configuration.region.east_asia") }, { TEXT("EAST_US"), TEXT("EastUs"), TEXT("realms.configuration.region.east_us") }, { TEXT("EAST_US_2"), TEXT("EastUs2"), TEXT("realms.configuration.region.east_us_2") },
	{ TEXT("FRANCE_CENTRAL"), TEXT("FranceCentral"), TEXT("realms.configuration.region.france_central") }, { TEXT("JAPAN_EAST"), TEXT("JapanEast"), TEXT("realms.configuration.region.japan_east") }, { TEXT("JAPAN_WEST"), TEXT("JapanWest"), TEXT("realms.configuration.region.japan_west") },
	{ TEXT("KOREA_CENTRAL"), TEXT("KoreaCentral"), TEXT("realms.configuration.region.korea_central") }, { TEXT("MEXICO_CENTRAL"), TEXT("MexicoCentral"), TEXT("realms.configuration.region.mexico_central") }, { TEXT("NORTH_CENTRAL_US"), TEXT("NorthCentralUs"), TEXT("realms.configuration.region.north_central_us") },
	{ TEXT("NORTH_EUROPE"), TEXT("NorthEurope"), TEXT("realms.configuration.region.north_europe") }, { TEXT("SOUTH_CENTRAL_US"), TEXT("SouthCentralUs"), TEXT("realms.configuration.region.south_central_us") }, { TEXT("SOUTHEAST_ASIA"), TEXT("SoutheastAsia"), TEXT("realms.configuration.region.southeast_asia") },
	{ TEXT("SOUTH_AFRICA_NORTH"), TEXT("SouthAfricaNorth"), TEXT("realms.configuration.region.south_africa_north") }, { TEXT("SWEDEN_CENTRAL"), TEXT("SwedenCentral"), TEXT("realms.configuration.region.sweden_central") }, { TEXT("UAE_NORTH"), TEXT("UAENorth"), TEXT("realms.configuration.region.uae_north") },
	{ TEXT("UK_SOUTH"), TEXT("UKSouth"), TEXT("realms.configuration.region.uk_south") }, { TEXT("WEST_CENTRAL_US"), TEXT("WestCentralUs"), TEXT("realms.configuration.region.west_central_us") }, { TEXT("WEST_EUROPE"), TEXT("WestEurope"), TEXT("realms.configuration.region.west_europe") },
	{ TEXT("WEST_US"), TEXT("WestUs"), TEXT("realms.configuration.region.west_us") }, { TEXT("WEST_US_2"), TEXT("WestUs2"), TEXT("realms.configuration.region.west_us_2") }, { TEXT("WEST_US_3"), TEXT("WestUs3"), TEXT("realms.configuration.region.west_us_3") }, { TEXT("INVALID_REGION"), TEXT("invalid"), TEXT("") } };
TConstArrayView<FMCRealmsRegion> MCRealms_Regions() { return GMCRealmsRegions; }
const FMCRealmsRegion* MCRealms_FindRegion(const FString& Name) { for (const FMCRealmsRegion& R : GMCRealmsRegions) if (Name.Equals(R.Id, ESearchCase::CaseSensitive) || Name.Equals(R.Name, ESearchCase::CaseSensitive)) return &R; return &GMCRealmsRegions[UE_ARRAY_COUNT(GMCRealmsRegions) - 1]; }
FString MCRealms_QualityIcon(int32 Q) { return Q >= 1 && Q <= 4 ? FString::Printf(TEXT("icon/ping_%d"), 6 - Q) : FString(TEXT("icon/ping_unknown")); }

bool FMCRealmsServer::IsOwn() const { return MCAccount().IsValid() && MCAccount().Id == OwnerId; }
bool FMCRealmsServer::PlayActive() const { return !bExpired && State == EMCRealmsState::Open && (IsCompatible() || NeedsUpgrade() || IsOwn()); } // shouldPlayButtonBeActive
FMCRealmsSlot& FMCRealmsServer::Slot(int32 i) { if (FMCRealmsSlot* S = Slots.Find(i)) return *S; return Slots.Add(i, FMCRealmsSlot::Defaults(i)); }
const FMCRealmsSlot& FMCRealmsServer::Slot(int32 i) const { if (const FMCRealmsSlot* S = Slots.Find(i)) return *S; static FMCRealmsSlot None; None = FMCRealmsSlot::Defaults(i); return None; }
FString FMCRealmsServer::WorldName(int32 i) const { const FString S = Slot(i).Options.GetSlotName(i); return bName ? Name + TEXT(" (") + S + TEXT(")") : S; }
TSharedRef<FMCRealmsServer> FMCRealmsServer::Copy() const { TSharedRef<FMCRealmsServer> S = MakeShared<FMCRealmsServer>(*this); for (auto& P : S->Slots) P.Value.Options = P.Value.Options.Copy(); return S; }
bool FMCRealmsServer::Same(const FMCRealmsServer& O) const { return Id == O.Id && bName == O.bName && Name.Equals(O.Name, ESearchCase::CaseSensitive) && Motd.Equals(O.Motd, ESearchCase::CaseSensitive) && State == O.State && Owner.Equals(O.Owner, ESearchCase::CaseSensitive) && bExpired == O.bExpired; }
void MCRealms_SortServers(TArray<FMCRealmsServerRef>& List)
{
	const FString Me = MCAccount().Name; const auto Key = [&Me](const FMCRealmsServer& S) { const bool Own = S.Owner.Equals(Me, ESearchCase::CaseSensitive); return (S.IsSnapshot() ? 0 : 32) + (S.State == EMCRealmsState::Uninitialized ? 0 : 16) + (S.bExpiredTrial ? 0 : 8) + (Own ? 0 : 4) + (S.bExpired ? 2 : 0) + (S.State == EMCRealmsState::Open ? 0 : 1); };
	List.StableSort([&Key](const FMCRealmsServerRef& A, const FMCRealmsServerRef& B) { const int32 X = Key(*A), Y = Key(*B); return X != Y ? X < Y : A->Id < B->Id; });
}

void FMCRealmsBackup::Put(TArray<TPair<FString, FString>>& Map, const FString& K, const FString& V)
{
	for (TPair<FString, FString>& P : Map) if (P.Key.Equals(K, ESearchCase::CaseSensitive)) { P.Value = V; return; } Map.Emplace(K, V); uint32 Cap = 16; while ((uint32)Map.Num() * 4 > Cap * 3) Cap *= 2;
	const auto At = [Cap](const FString& S) { uint32 H = 0; for (const TCHAR C : S) H = H * 31 + (uint16)C; return (H ^ (H >> 16)) & (Cap - 1); }; Map.StableSort([&At](const TPair<FString, FString>& A, const TPair<FString, FString>& B) { return At(A.Key) < At(B.Key); });
}
const FString* FMCRealmsBackup::Meta(const FString& K) const { for (const TPair<FString, FString>& P : Metadata) if (P.Key.Equals(K, ESearchCase::CaseSensitive)) return &P.Value; return nullptr; }

static FMCRealmsOptions MCRealms_ReadOptions(const FString& Json)
{
	FMCRealmsOptions R; const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(Json); if (!O) return R; R.SpawnProtection = (int32)MCRealmsJson_Long(*O, TEXT("spawnProtection"), 0); R.bForceGameMode = MCRealmsJson_Bool(*O, TEXT("forceGameMode"), false); R.Difficulty = (int32)MCRealmsJson_Long(*O, TEXT("difficulty"), 2); R.GameMode = (int32)MCRealmsJson_Long(*O, TEXT("gameMode"), 0);
	R.SlotName = MCRealmsJson_Str(*O, TEXT("slotName")); R.Version = MCRealmsJson_Str(*O, TEXT("version")); R.Compatibility = (EMCRealmsCompat)MCRealms_Index(GMCRealmsCompats, MCRealmsJson_Str(*O, TEXT("compatibility")), 0); R.TemplateId = MCRealmsJson_Long(*O, TEXT("worldTemplateId"), -1); R.bTemplateImage = MCRealmsJson_Str(*O, TEXT("worldTemplateImage"), R.TemplateImage); return R;
}
static FMCRealmsServerRef MCRealms_ReadServer(const TSharedPtr<FJsonObject>& P)
{
	const TSharedRef<FMCRealmsServer> S = MakeShared<FMCRealmsServer>(); const TArray<TSharedPtr<FJsonValue>>* A = nullptr; const TSharedPtr<FJsonObject>* Sub = nullptr;
	if (P)
	{
		const FJsonObject& O = *P; S->Id = MCRealmsJson_Long(O, TEXT("id"), -1); S->bSubscriptionId = MCRealmsJson_Str(O, TEXT("remoteSubscriptionId"), S->SubscriptionId); S->bName = MCRealmsJson_Str(O, TEXT("name"), S->Name); S->Motd = MCRealmsJson_Str(O, TEXT("motd")); static const TCHAR* const States[] = { TEXT("CLOSED"), TEXT("OPEN"), TEXT("UNINITIALIZED") }; S->State = (EMCRealmsState)MCRealms_Index(States, MCRealmsJson_Str(O, TEXT("state")), 0);
		S->Owner = MCRealmsJson_Str(O, TEXT("owner")); MCRealmsJson_Id(O, TEXT("ownerUUID"), S->OwnerId); S->bExpired = MCRealmsJson_Bool(O, TEXT("expired"), false); S->bExpiredTrial = MCRealmsJson_Bool(O, TEXT("expiredTrial"), false); S->DaysLeft = (int32)MCRealmsJson_Long(O, TEXT("daysLeft"), 0); S->WorldType = (EMCRealmsWorldType)MCRealms_Index(GMCRealmsTypes, MCRealmsJson_Str(O, TEXT("worldType")), 0);
		S->bHardcore = MCRealmsJson_Bool(O, TEXT("isHardcore"), false); S->GameMode = (int32)MCRealmsJson_Long(O, TEXT("gameMode"), -1); S->ActiveSlot = (int32)MCRealmsJson_Long(O, TEXT("activeSlot"), -1); S->MinigameName = MCRealmsJson_Str(O, TEXT("minigameName")); S->MinigameId = (int32)MCRealmsJson_Long(O, TEXT("minigameId"), -1); S->bMinigameImage = MCRealmsJson_Str(O, TEXT("minigameImage"), S->MinigameImage);
		S->ParentId = MCRealmsJson_Long(O, TEXT("parentWorldId"), -1); S->ParentWorldName = MCRealmsJson_Str(O, TEXT("parentWorldName")); S->ActiveVersion = MCRealmsJson_Str(O, TEXT("activeVersion")); S->Compatibility = (EMCRealmsCompat)MCRealms_Index(GMCRealmsCompats, MCRealmsJson_Str(O, TEXT("compatibility")), 0);
		if (O.TryGetObjectField(TEXT("regionSelectionPreference"), Sub)) { const int32 N = (int32)MCRealmsJson_Long(**Sub, TEXT("regionSelectionPreference"), 0); S->RegionPref.Preference = N >= 0 && N <= 2 ? N : 0; FString R; if (MCRealmsJson_Str(**Sub, TEXT("preferredRegion"), R)) S->RegionPref.Region = MCRealms_FindRegion(R); }
		if (O.TryGetArrayField(TEXT("players"), A)) for (const TSharedPtr<FJsonValue>& V : *A) if (V && V->TryGetObject(Sub)) { FMCRealmsPlayer L; L.Name = MCRealmsJson_Str(**Sub, TEXT("name")); MCRealmsJson_Id(**Sub, TEXT("uuid"), L.Id); L.bOperator = MCRealmsJson_Bool(**Sub, TEXT("operator"), false); L.bAccepted = MCRealmsJson_Bool(**Sub, TEXT("accepted"), false); L.bOnline = MCRealmsJson_Bool(**Sub, TEXT("online"), false); S->Players.Add(L); }
		if (O.TryGetArrayField(TEXT("slots"), A)) for (const TSharedPtr<FJsonValue>& V : *A) if (V && V->TryGetObject(Sub))
		{
			FMCRealmsSlot L; L.SlotId = (int32)MCRealmsJson_Long(**Sub, TEXT("slotId"), 0); L.Options = MCRealms_ReadOptions(MCRealmsJson_Str(**Sub, TEXT("options"))); const TArray<TSharedPtr<FJsonValue>>* Set = nullptr; const TSharedPtr<FJsonObject>* One = nullptr;
			if ((*Sub)->TryGetArrayField(TEXT("settings"), Set)) for (const TSharedPtr<FJsonValue>& W : *Set) if (W && W->TryGetObject(One)) L.Settings.Emplace(MCRealmsJson_Str(**One, TEXT("name")), MCRealmsJson_Str(**One, TEXT("value"))); S->Slots.Add(L.SlotId, L);
		}
	}
	S->Players.StableSort([](const FMCRealmsPlayer& X, const FMCRealmsPlayer& Y) { return X.bAccepted != Y.bAccepted ? X.bAccepted : X.Name.ToLower().Compare(Y.Name.ToLower(), ESearchCase::CaseSensitive) < 0; }); for (int32 i = 1; i <= 3; ++i) if (!S->Slots.Contains(i)) S->Slots.Add(i, FMCRealmsSlot::Defaults(i)); return S;
}
static TArray<FMCRealmsServerRef> MCRealms_ReadServers(const FString& Json) { TArray<FMCRealmsServerRef> R; const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(Json); const TArray<TSharedPtr<FJsonValue>>* A = nullptr; const TSharedPtr<FJsonObject>* S = nullptr; if (O && O->TryGetArrayField(TEXT("servers"), A)) { for (const TSharedPtr<FJsonValue>& V : *A) if (V && V->TryGetObject(S)) R.Add(MCRealms_ReadServer(*S)); } else UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Could not parse McoServerList")); return R; }
static bool MCRealms_ReadText(const FJsonObject& O, const TCHAR* K, FMCRealmsText& Out) { const TSharedPtr<FJsonObject>* S = nullptr; if (!O.TryGetObjectField(K, S) || !MCRealmsJson_Str(**S, TEXT("translationKey"), Out.Key)) return false; const TArray<TSharedPtr<FJsonValue>>* A = nullptr; if ((*S)->TryGetArrayField(TEXT("args"), A)) for (const TSharedPtr<FJsonValue>& V : *A) { FString T; if (V) V->TryGetString(T); Out.Args.Add(T); } return true; }
static bool MCRealms_ReadNotification(const FJsonObject& O, FMCRealmsNotification& N)
{
	FString Type; if (!MCRealmsJson_Id(O, TEXT("notificationUuid"), N.Id) || !MCRealmsJson_Str(O, TEXT("type"), Type)) return false; N.bDismissable = MCRealmsJson_Bool(O, TEXT("dismissable"), true); N.bSeen = MCRealmsJson_Bool(O, TEXT("seen"), false);
	if (Type == TEXT("visitUrl")) { N.Kind = FMCRealmsNotification::EKind::VisitUrl; return MCRealmsJson_Str(O, TEXT("url"), N.Url) && !N.Url.IsEmpty() && MCRealms_ReadText(O, TEXT("buttonText"), N.ButtonText) && MCRealms_ReadText(O, TEXT("message"), N.Message); }
	if (Type == TEXT("infoPopup"))
	{
		N.Kind = FMCRealmsNotification::EKind::InfoPopup; if (!MCRealms_ReadText(O, TEXT("title"), N.Title) || !MCRealms_ReadText(O, TEXT("message"), N.Message) || !MCRealmsJson_Str(O, TEXT("image"), N.Image)) return false;
		const TSharedPtr<FJsonObject>* U = nullptr; if (O.TryGetObjectField(TEXT("urlButton"), U)) { N.bUrlButton = true; if (!MCRealmsJson_Str(**U, TEXT("url"), N.Url) || !MCRealms_ReadText(**U, TEXT("urlText"), N.ButtonText)) return false; }
	}
	return true;
}
FMCRealmsUploadSession FMCRealmsUploadSession::Parse(const FString& Json)
{
	FMCRealmsUploadSession R; const TSharedPtr<FJsonObject> Root = MCRealmsJson_Object(Json); const TSharedPtr<FJsonObject>* P = nullptr; if (!Root || !Root->TryGetObjectField(TEXT("result"), P)) return R; const FJsonObject& O = **P; R.bValid = true;
	R.Token = MCRealmsJson_Str(O, TEXT("token")); R.UploadUrl = MCRealmsJson_Str(O, TEXT("uploadUrl")); R.StatusUrl = MCRealmsJson_Str(O, TEXT("statusUrl")); R.CompleteUrl = MCRealmsJson_Str(O, TEXT("completeUrl")); R.CancelUrl = MCRealmsJson_Str(O, TEXT("cancelUrl")); R.RenewUrl = MCRealmsJson_Str(O, TEXT("renewUrl")); R.ExpiresAt = MCRealmsJson_Str(O, TEXT("expiresAtUtc"));
	if (MCRealmsJson_Get(O, TEXT("supportsBlockUpload"))) R.BlockUpload = MCRealmsJson_Bool(O, TEXT("supportsBlockUpload"), false) ? 1 : 0; O.TryGetNumberField(TEXT("maxSinglePutSizeBytes"), R.MaxSinglePut); O.TryGetNumberField(TEXT("recommendedBlockSizeBytes"), R.BlockSize); O.TryGetNumberField(TEXT("maxBlockCount"), R.MaxBlocks); O.TryGetNumberField(TEXT("maxUploadSizeBytes"), R.MaxSize); O.TryGetNumberField(TEXT("maxParallelPuts"), R.MaxParallel);
	const TArray<TSharedPtr<FJsonValue>>* A = nullptr; if (O.TryGetArrayField(TEXT("acceptedArchiveFormats"), A)) { R.bFormats = true; for (const TSharedPtr<FJsonValue>& V : *A) { FString S; if (V && V->TryGetString(S)) R.Formats.Add(S); } } return R;
}

// ---- writing: Gson leaves null fields out ----
using FMCRealmsWriter = TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;
static FString MCRealmsJson_Write(TFunctionRef<void(FMCRealmsWriter&)> Fill) { FString S; const TSharedRef<FMCRealmsWriter> W = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&S); Fill(*W); W->Close(); return S; }
static void MCRealms_WriteSlot(FMCRealmsWriter& W, int32 SlotId, const FMCRealmsOptions& O, bool bHardcore) // RealmsSlotUpdateDto
{
	W.WriteValue(TEXT("slotId"), SlotId); W.WriteValue(TEXT("spawnProtection"), O.SpawnProtection); W.WriteValue(TEXT("forceGameMode"), O.bForceGameMode); W.WriteValue(TEXT("difficulty"), O.Difficulty); W.WriteValue(TEXT("gameMode"), O.GameMode); W.WriteValue(TEXT("slotName"), O.GetSlotName(SlotId)); W.WriteValue(TEXT("version"), O.Version);
	W.WriteValue(TEXT("compatibility"), MCRealms_Name(O.Compatibility)); W.WriteValue(TEXT("worldTemplateId"), O.TemplateId); if (O.bTemplateImage) W.WriteValue(TEXT("worldTemplateImage"), O.TemplateImage); W.WriteValue(TEXT("hardcore"), bHardcore);
}
static FString MCRealms_Ids(const TArray<FGuid>& Ids) { return MCRealmsJson_Write([&](FMCRealmsWriter& W) { W.WriteArrayStart(); for (const FGuid& I : Ids) W.WriteValue(I.ToString(EGuidFormats::DigitsWithHyphensLower)); W.WriteArrayEnd(); }); }

// ---- the client ----
static TSet<FGuid> GMCRealmsBlocked; static FCriticalSection GMCRealmsBlockedLock;
void FMCRealmsClient::SetBlocked(const TSet<FGuid>& Ids) { FScopeLock S(&GMCRealmsBlockedLock); GMCRealmsBlocked = Ids; }

FMCRealmsClientRef FMCRealmsClient::Get()
{
	static TSharedPtr<FMCRealmsClient, ESPMode::ThreadSafe> One; const FMCAccount& A = MCAccount(); if (One && One->AccessToken == A.AccessToken && One->Name == A.Name) return One.ToSharedRef(); // a new sign-in gives a new client
	One = MakeShared<FMCRealmsClient, ESPMode::ThreadSafe>(); One->bSignedIn = A.IsValid(); One->Name = A.Name; One->AccessToken = A.AccessToken; if (One->bSignedIn) One->Sid = TEXT("token:") + A.AccessToken + TEXT(":") + MCRealms_Undashed(A.Id); // User.getSessionId
	FString H; if (FParse::Value(FCommandLine::Get(), TEXT("-mcrealmshost="), H) && MCRealmsHttp_IsLocal(H)) { H.RemoveFromEnd(TEXT("/")); One->bLocal = true; One->LocalHost = H; }
	if (!One->bLocal && (FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) || FParse::Value(FCommandLine::Get(), TEXT("-mcserviceshost="), H) || FParse::Value(FCommandLine::Get(), TEXT("-mcsessionhost="), H))) One->bSignedIn = false; // a test run never sends its token to the real service (as Net/MCFriendsService.cpp)
	return One.ToSharedRef();
}

static FString MCRealms_Quote(const FString& S, const TCHAR* Legal)
{
	const FTCHARToUTF8 U(*S); FString R; for (int32 i = 0; i < U.Length(); ++i) { const uint8 C = (uint8)U.Get()[i]; if (C < 128 && (FChar::IsAlnum((TCHAR)C) || (C && FCString::Strchr(Legal, (TCHAR)C)))) R += (TCHAR)C; else R += FString::Printf(TEXT("%%%02X"), C); } return R;
}
static FString MCRealms_BuildUrl(const FString& Host, const FString& Path, const FString& Query) { return Host + TEXT("/") + MCRealms_Quote(Path, TEXT("-_.!~*'(),;:$&+=@/")) + (Query.IsEmpty() ? FString() : TEXT("?") + MCRealms_Quote(Query, TEXT("-_.!~*'(),;:$&+=@/?[]"))); }
FString FMCRealmsClient::Url(const FString& Path, const FString& Query) { return MCRealms_BuildUrl(bLocal ? LocalHost : FString(HasFlag(TEXT("realms_in_aks")) ? TEXT("https://java.frontendlegacy.realms.minecraft-services.net") : TEXT("https://pc.realms.minecraft.net")), Path, Query); }
FString FMCRealmsClient::UrlV2(const FString& Path, const FString& Query) const { return MCRealms_BuildUrl(bLocal ? LocalHost : FString(TEXT("https://java.frontend.realms.minecraft-services.net")), Path, Query); }

bool FMCRealmsClient::HasFlag(const TCHAR* Flag)
{
	FScopeLock S(&FlagsLock); if (!bFlagsRead) // fetchFeatureFlags, once
	{
		bFlagsRead = true; FMCRealmsFail F; const FString J = Execute(Request(TEXT("GET"), MCRealms_BuildUrl(bLocal ? LocalHost : FString(TEXT("https://pc.realms.minecraft.net")), TEXT("feature/v1"), FString()), nullptr, 10000), F);
		if (F) { UE_LOG(LogMCUnreal, Warning, TEXT("REALMS: Failed to fetch Realms feature flags: %s"), *F.Error.LogMessage()); } else if (const TSharedPtr<FJsonValue> V = MCRealmsJson_Value(J)) { const TArray<TSharedPtr<FJsonValue>>* A = nullptr; if (V->TryGetArray(A)) for (const TSharedPtr<FJsonValue>& E : *A) { FString T; if (E && E->TryGetString(T)) Flags.Add(T); } }
	}
	return Flags.Contains(Flag);
}

FMCRealmsHttp FMCRealmsClient::Request(const TCHAR* Verb, const FString& InUrl, const FString* Body, int32 ReadMs, int32 ConnectMs) const
{
	FMCRealmsHttp Q; Q.Verb = Verb; Q.Url = InUrl; Q.ReadMs = ReadMs; Q.ConnectMs = ConnectMs; if (Body) { Q.bBody = true; const FTCHARToUTF8 U(**Body); Q.Body.Append((const uint8*)U.Get(), U.Length()); Q.Headers.Emplace(TEXT("Content-Type"), TEXT("application/json; charset=utf-8")); } return Q;
}
FMCRealmsHttp FMCRealmsClient::RequestV2(FMCRealmsHttp Q) const { Q.Headers.Emplace(TEXT("x-mojangauth"), AccessToken); if (bLocal) Q.Headers.Emplace(TEXT("X-Realms-Platform"), TEXT("Java")); return Q; }
FMCRealmsHttp FMCRealmsClient::ContentV2(const FString& Path, const FString& Query, const FString& Body) const { FMCRealmsHttp Q = RequestV2(Request(TEXT("POST"), UrlV2(Path, Query), &Body)); Q.Headers.Emplace(TEXT("Client-Version"), MC_VERSION_NAME); if (!bLocal) Q.Headers.Emplace(TEXT("X-Realms-Platform"), TEXT("Java")); Q.bFollow = false; return Q; }

FString FMCRealmsClient::Execute(FMCRealmsHttp Q, FMCRealmsFail& F, bool bRequireOk)
{
	if (!bSignedIn) { FMCRealmsError E; E.Kind = FMCRealmsError::EKind::Authentication; F.Set(E); return FString(); } // no account: the service would answer 401, so nothing is sent
	Q.Headers.Emplace(TEXT("Cookie"), TEXT("sid=") + Sid + TEXT(";user=") + Name + TEXT(";version=") MC_VERSION_NAME); Q.Headers.Emplace(TEXT("Client-Ref"), MC_VERSION_NAME); Q.Headers.Emplace(TEXT("X-NetworkProtocolVersion"), TEXT("778")); Q.Headers.Emplace(TEXT("Is-Prerelease"), TEXT("false"));
	const FMCRealmsHttpAnswer A = Q.Send(); const FString RetryAfter = A.Header(TEXT("Retry-After")); if (!A.Code) { F.Set(FMCRealmsError::Custom(500, TEXT("mco.errorMessage.realmsService.connectivity"), { A.Error })); return FString(); }
	if (A.Code == 503 || A.Code == 277) { F.Set(FMCRealmsError::Custom(A.Code, TEXT("mco.errorMessage.retry")), bRequireOk ? RetryAfter : FString()); F.bRetry = true; const int32 D = RetryAfter.IsNumeric() && !RetryAfter.Contains(TEXT(".")) ? FCString::Atoi(*RetryAfter) : 5; F.DelaySeconds = D >= 0 && D <= 120 ? D : 5; return FString(); } // RetryCallException.java
	const FString Text = A.Text(); if (A.Code >= 200 && A.Code < 300) return Text; if (bRequireOk) { FMCRealmsError E; E.HttpCode = A.Code; F.Set(E, RetryAfter); return FString(); }
	if (A.Code == 401) { FMCRealmsError E; E.Kind = FMCRealmsError::EKind::Authentication; E.bMessage = true; E.Message = A.Header(TEXT("WWW-Authenticate")); UE_LOG(LogMCUnreal, Log, TEXT("REALMS: Could not authorize you against Realms server")); F.Set(E); return FString(); }
	F.Set(A.Header(TEXT("Content-Type")).StartsWith(TEXT("text/html")) ? FMCRealmsError::Html(A.Code, Text) : FMCRealmsError::Parse(A.Code, Text)); return FString();
}
static bool MCRealms_True(const FString& S) { return S.Equals(TEXT("true"), ESearchCase::IgnoreCase); }
static const FString GMCRealmsNoBody;

TArray<FMCRealmsServerRef> FMCRealmsClient::ListRealms(FMCRealmsFail& F) { const FString J = Execute(Request(TEXT("GET"), Url(TEXT("worlds"))), F); return F ? TArray<FMCRealmsServerRef>() : MCRealms_ReadServers(J); } // a release never asks for /listUserWorldsOfType/any
TArray<FMCRealmsServerRef> FMCRealmsClient::ListSnapshotEligibleRealms(FMCRealmsFail& F) { const FString J = Execute(Request(TEXT("GET"), Url(TEXT("worlds/listPrereleaseEligibleWorlds"))), F); return F ? TArray<FMCRealmsServerRef>() : MCRealms_ReadServers(J); }
FMCRealmsServerRef FMCRealmsClient::CreateSnapshotRealm(int64 Parent, FMCRealmsFail& F) { const FString P = FString::Printf(TEXT("%lld"), Parent); return MCRealms_ReadServer(MCRealmsJson_Object(Execute(Request(TEXT("POST"), Url(TEXT("worlds/") + P + TEXT("/createPrereleaseRealm")), &P), F))); }
TArray<FMCRealmsNotification> FMCRealmsClient::GetNotifications(FMCRealmsFail& F)
{
	TArray<FMCRealmsNotification> R; const FString J = Execute(Request(TEXT("GET"), Url(TEXT("notifications"))), F); if (F) return R; const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(J); const TArray<TSharedPtr<FJsonValue>>* A = nullptr; const TSharedPtr<FJsonObject>* E = nullptr;
	if (O && O->TryGetArrayField(TEXT("notifications"), A)) for (const TSharedPtr<FJsonValue>& V : *A) { FMCRealmsNotification N; if (!V || !V->TryGetObject(E) || !MCRealms_ReadNotification(**E, N)) { UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Could not parse list of RealmsNotifications")); break; } R.Add(N); } return R;
}
void FMCRealmsClient::NotificationsSeen(const TArray<FGuid>& Ids, FMCRealmsFail& F) { const FString B = MCRealms_Ids(Ids); Execute(Request(TEXT("POST"), Url(TEXT("notifications/seen")), &B), F); }
void FMCRealmsClient::NotificationsDismiss(const TArray<FGuid>& Ids, FMCRealmsFail& F) { const FString B = MCRealms_Ids(Ids); Execute(Request(TEXT("POST"), Url(TEXT("notifications/dismiss")), &B), F); }
FMCRealmsServerRef FMCRealmsClient::GetOwnRealm(int64 Id, FMCRealmsFail& F) { const FString J = Execute(Request(TEXT("GET"), Url(FString::Printf(TEXT("worlds/%lld"), Id))), F); return F ? nullptr : MCRealms_ReadServer(MCRealmsJson_Object(J)); }
FMCRealmsTier FMCRealmsClient::GetTier(int64 Id, FMCRealmsFail& F)
{
	FMCRealmsTier T; const FString J = Execute(Request(TEXT("GET"), Url(FString::Printf(TEXT("worlds/%lld/configuration/tier"), Id))), F); if (F) return T; const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(J);
	const auto Read = [&O](const TCHAR* K, FMCRealmsRange& R) { const TSharedPtr<FJsonObject>* S = nullptr; if (!O || !O->TryGetObjectField(K, S)) return false; R.Min = (int32)MCRealmsJson_Long(**S, TEXT("min"), 0); R.Max = (int32)MCRealmsJson_Long(**S, TEXT("max"), 0); R.Default = (int32)MCRealmsJson_Long(**S, TEXT("defaultValue"), 0); R.bCurrent = MCRealmsJson_Get(**S, TEXT("current")).IsValid(); R.Current = (int32)MCRealmsJson_Long(**S, TEXT("current"), 0); return true; };
	if (!Read(TEXT("renderDistance"), T.Render) || !Read(TEXT("simDistance"), T.Simulation)) F.Set(FMCRealmsError::Custom(500, TEXT("mco.errorMessage.realmsService.configurationError"))); return T;
}
void FMCRealmsClient::UpdateRenderDistance(int64 Id, int32 V, FMCRealmsFail& F) { Execute(Request(TEXT("PUT"), Url(FString::Printf(TEXT("worlds/%lld/configuration/renderDistance/%d"), Id, V)), &GMCRealmsNoBody), F); }
void FMCRealmsClient::UpdateSimulationDistance(int64 Id, int32 V, FMCRealmsFail& F) { Execute(Request(TEXT("PUT"), Url(FString::Printf(TEXT("worlds/%lld/configuration/simDistance/%d"), Id, V)), &GMCRealmsNoBody), F); }
static int32 MCRealms_Quality(const FJsonObject& O) { const int32 Q = (int32)MCRealmsJson_Long(O, TEXT("serviceQuality"), 5); return Q >= 1 && Q <= 5 ? Q : 5; }
TArray<FMCRealmsRegionData> FMCRealmsClient::GetPreferredRegions(FMCRealmsFail& F) { TArray<FMCRealmsRegionData> R; const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(Execute(Request(TEXT("GET"), Url(TEXT("regions/preferredRegions"))), F)); const TArray<TSharedPtr<FJsonValue>>* A = nullptr; const TSharedPtr<FJsonObject>* E = nullptr; if (O && O->TryGetArrayField(TEXT("regionDataList"), A)) for (const TSharedPtr<FJsonValue>& V : *A) if (V && V->TryGetObject(E)) R.Add({ MCRealms_FindRegion(MCRealmsJson_Str(**E, TEXT("regionName"))), MCRealms_Quality(**E) }); return R; }
FMCRealmsOnline FMCRealmsClient::GetLiveStats(FMCRealmsFail& F)
{
	FMCRealmsOnline R; const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(Execute(Request(TEXT("GET"), Url(TEXT("activities/liveplayerlist"))), F)); const TArray<TSharedPtr<FJsonValue>>* A = nullptr; const TSharedPtr<FJsonObject>* E = nullptr; FGuid Me; FGuid::Parse(Sid.Right(32), Me);
	if (O && O->TryGetArrayField(TEXT("lists"), A)) for (const TSharedPtr<FJsonValue>& V : *A) if (V && V->TryGetObject(E))
	{
		TArray<FGuid>& L = R.Add(MCRealmsJson_Long(**E, TEXT("serverId"), -1)); const TArray<TSharedPtr<FJsonValue>>* P = nullptr; FString T; const TSharedPtr<FJsonObject>* One = nullptr; // the list is JSON in a string
		if (MCRealmsJson_Str(**E, TEXT("playerList"), T)) if (const TSharedPtr<FJsonValue> In = MCRealmsJson_Value(T)) if (In->TryGetArray(P)) for (const TSharedPtr<FJsonValue>& W : *P) { FGuid Id; if (W && W->TryGetObject(One) && MCRealmsJson_Id(**One, TEXT("playerId"), Id) && Id != Me) L.Add(Id); }
	}
	return R;
}
FMCRealmsJoinInfo FMCRealmsClient::Join(int64 Id, FMCRealmsFail& F)
{
	FMCRealmsJoinInfo R; const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(Execute(Request(TEXT("GET"), Url(FString::Printf(TEXT("worlds/v1/%lld/join/pc"), Id)), nullptr, 30000), F)); if (!O) return R; const TSharedPtr<FJsonObject>* S = nullptr;
	R.bAddress = MCRealmsJson_Str(*O, TEXT("address"), R.Address); MCRealmsJson_Str(*O, TEXT("resourcePackUrl"), R.PackUrl); MCRealmsJson_Str(*O, TEXT("resourcePackHash"), R.PackHash);
	if (O->TryGetObjectField(TEXT("sessionRegionData"), S)) { R.bRegionData = true; FString N; if (MCRealmsJson_Str(**S, TEXT("regionName"), N)) R.Region = MCRealms_FindRegion(N); if (MCRealmsJson_Get(**S, TEXT("serviceQuality"))) R.Quality = MCRealms_Quality(**S); } return R;
}
void FMCRealmsClient::InitializeRealm(int64 Id, const FString& InName, const FString& Motd, FMCRealmsFail& F) { const FString B = MCRealmsJson_Write([&](FMCRealmsWriter& W) { W.WriteObjectStart(); W.WriteValue(TEXT("name"), InName); W.WriteValue(TEXT("description"), Motd); W.WriteObjectEnd(); }); Execute(Request(TEXT("POST"), Url(FString::Printf(TEXT("worlds/%lld/initialize"), Id)), &B, 10000), F); }
bool FMCRealmsClient::HasParentalConsent(FMCRealmsFail& F) { return MCRealms_True(Execute(Request(TEXT("GET"), Url(TEXT("mco/available"))), F)); }
EMCRealmsCompatible FMCRealmsClient::ClientCompatible(FMCRealmsFail& F) { const FString S = Execute(Request(TEXT("GET"), Url(TEXT("mco/client/compatible"))), F); if (F || S == TEXT("OTHER")) return EMCRealmsCompatible::Other; if (S == TEXT("COMPATIBLE")) return EMCRealmsCompatible::Compatible; if (S != TEXT("OUTDATED")) F.Set(FMCRealmsError::Custom(500, TEXT("mco.errorMessage.realmsService.unknownCompatibility"), { S })); return EMCRealmsCompatible::Outdated; }
void FMCRealmsClient::Uninvite(int64 Id, const FGuid& P, FMCRealmsFail& F) { Execute(Request(TEXT("DELETE"), Url(FString::Printf(TEXT("invites/%lld/invite/%s"), Id, *MCRealms_Undashed(P)))), F); }
void FMCRealmsClient::UninviteMyself(int64 Id, FMCRealmsFail& F) { Execute(Request(TEXT("DELETE"), Url(FString::Printf(TEXT("invites/%lld"), Id))), F); }
TArray<FMCRealmsPlayer> FMCRealmsClient::Invite(int64 Id, const FString& P, FMCRealmsFail& F) { const FString B = MCRealmsJson_Write([&](FMCRealmsWriter& W) { W.WriteObjectStart(); W.WriteValue(TEXT("name"), P); W.WriteObjectEnd(); }); const FString J = Execute(Request(TEXT("POST"), Url(FString::Printf(TEXT("invites/%lld"), Id)), &B), F); return F ? TArray<FMCRealmsPlayer>() : MCRealms_ReadServer(MCRealmsJson_Object(J))->Players; }
TArray<FMCRealmsInviteCode> FMCRealmsClient::InviteCodes(int64 Id, FMCRealmsFail& F)
{
	TArray<FMCRealmsInviteCode> R; const TSharedPtr<FJsonValue> V = MCRealmsJson_Value(Execute(RequestV2(Request(TEXT("GET"), UrlV2(TEXT("api/v1.0/invite/codes"), FString::Printf(TEXT("realmId=%lld"), Id)))), F)); if (!V) return R;
	const TArray<TSharedPtr<FJsonValue>>* A = nullptr; const TSharedPtr<FJsonObject>* O = nullptr; if (!V->TryGetArray(A) && V->TryGetObject(O)) (*O)->TryGetArrayField(TEXT("result"), A);
	if (A) for (const TSharedPtr<FJsonValue>& E : *A) if (E && E->TryGetObject(O)) { FMCRealmsInviteCode C; C.Code = MCRealmsJson_Str(**O, TEXT("code")); C.ExpirationMs = MCRealmsJson_Long(**O, TEXT("expirationDate"), -1); C.bEnabled = MCRealmsJson_Bool(**O, TEXT("enabled"), false); if (!C.Code.IsEmpty()) R.Add(C); } return R;
}
static FString MCRealms_CodeBody(const FString* Code, int64 Id, bool bEnabled, int64 Expiration) { return MCRealmsJson_Write([&](FMCRealmsWriter& W) { W.WriteObjectStart(); if (Code) W.WriteValue(TEXT("linkId"), *Code); W.WriteValue(TEXT("realmId"), Id); W.WriteValue(TEXT("enabled"), bEnabled); if (Expiration >= 0) W.WriteValue(TEXT("expirationDate"), Expiration); W.WriteObjectEnd(); }); }
void FMCRealmsClient::CreateInviteCode(int64 Id, bool bEnabled, int64 Expiration, FMCRealmsFail& F) { const FString B = MCRealms_CodeBody(nullptr, Id, bEnabled, Expiration); Execute(RequestV2(Request(TEXT("POST"), UrlV2(TEXT("api/v1.0/invite/codes")), &B)), F); }
void FMCRealmsClient::UpdateInviteCode(int64 Id, const FString& Code, bool bEnabled, int64 Expiration, FMCRealmsFail& F) { const FString B = MCRealms_CodeBody(&Code, Id, bEnabled, Expiration); Execute(RequestV2(Request(TEXT("POST"), UrlV2(TEXT("api/v1.0/invite/codes/update")), &B)), F); }
void FMCRealmsClient::DeleteInviteCode(const FString& Code, FMCRealmsFail& F) { Execute(RequestV2(Request(TEXT("DELETE"), UrlV2(TEXT("api/v1.0/invite/codes/delete/") + Code))), F); }
void FMCRealmsClient::RedeemInviteCode(const FString& Code, FMCRealmsFail& F) { FMCRealmsHttp Q = RequestV2(Request(TEXT("POST"), UrlV2(TEXT("api/v1.0/invite/codes/use/") + Code.TrimStartAndEnd().Replace(TEXT("/"), TEXT(""))), &GMCRealmsNoBody)); Q.Headers.Emplace(TEXT("Accept"), TEXT("application/json")); Execute(MoveTemp(Q), F); }
TArray<FMCRealmsBackup> FMCRealmsClient::BackupsFor(int64 Id, FMCRealmsFail& F)
{
	TArray<FMCRealmsBackup> R; const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(Execute(Request(TEXT("GET"), Url(FString::Printf(TEXT("worlds/%lld/backups"), Id))), F)); const TArray<TSharedPtr<FJsonValue>>* A = nullptr; const TSharedPtr<FJsonObject>* E = nullptr; const TSharedPtr<FJsonObject>* M = nullptr;
	if (O && O->TryGetArrayField(TEXT("backups"), A)) for (const TSharedPtr<FJsonValue>& V : *A) if (V && V->TryGetObject(E)) { FMCRealmsBackup B; B.Id = MCRealmsJson_Str(**E, TEXT("backupId")); B.LastModifiedMs = MCRealmsJson_Long(**E, TEXT("lastModifiedDate"), 0); B.Size = MCRealmsJson_Long(**E, TEXT("size"), 0); if ((*E)->TryGetObjectField(TEXT("metadata"), M)) for (const auto& P : (*M)->Values) { FString T; if (P.Value && P.Value->Type != EJson::Null && P.Value->TryGetString(T)) FMCRealmsBackup::Put(B.Metadata, FString(*P.Key), T); } R.Add(MoveTemp(B)); } return R;
}
void FMCRealmsClient::UpdateConfiguration(int64 Id, const FString& InName, const FString& Description, const FMCRealmsRegionPref& Pref, int32 SlotId, const FMCRealmsOptions& Options, const FMCRealmsSettings& Settings, FMCRealmsFail& F)
{
	const FString B = MCRealmsJson_Write([&](FMCRealmsWriter& W)
	{
		W.WriteObjectStart(); W.WriteObjectStart(TEXT("options")); MCRealms_WriteSlot(W, SlotId, Options, MCRealms_IsHardcore(Settings)); W.WriteObjectEnd(); W.WriteArrayStart(TEXT("settings")); for (const TPair<FString, FString>& S : Settings) { W.WriteObjectStart(); W.WriteValue(TEXT("name"), S.Key); W.WriteValue(TEXT("value"), S.Value); W.WriteObjectEnd(); } W.WriteArrayEnd();
		W.WriteObjectStart(TEXT("regionSelectionPreference")); W.WriteValue(TEXT("regionSelectionPreference"), Pref.Preference); if (Pref.Region) W.WriteValue(TEXT("preferredRegion"), Pref.Region->Id); W.WriteObjectEnd(); W.WriteObjectStart(TEXT("description")); W.WriteValue(TEXT("name"), InName); W.WriteValue(TEXT("description"), Description); W.WriteObjectEnd(); W.WriteObjectEnd();
	});
	Execute(Request(TEXT("POST"), Url(FString::Printf(TEXT("worlds/%lld/configuration"), Id)), &B), F);
}
void FMCRealmsClient::UpdateSlot(int64 Id, int32 SlotId, const FMCRealmsOptions& Options, const FMCRealmsSettings& Settings, FMCRealmsFail& F) { const FString B = MCRealmsJson_Write([&](FMCRealmsWriter& W) { W.WriteObjectStart(); MCRealms_WriteSlot(W, SlotId, Options, MCRealms_IsHardcore(Settings)); W.WriteObjectEnd(); }); Execute(Request(TEXT("POST"), Url(FString::Printf(TEXT("worlds/%lld/slot/%d"), Id, SlotId)), &B), F); }
bool FMCRealmsClient::SwitchSlot(int64 Id, int32 SlotId, FMCRealmsFail& F) { return MCRealms_True(Execute(Request(TEXT("PUT"), Url(FString::Printf(TEXT("worlds/%lld/slot/%d"), Id, SlotId)), &GMCRealmsNoBody), F)); }
void FMCRealmsClient::RestoreWorld(int64 Id, const FString& Backup, FMCRealmsFail& F) { Execute(Request(TEXT("PUT"), Url(FString::Printf(TEXT("worlds/%lld/backups"), Id), TEXT("backupId=") + Backup), &GMCRealmsNoBody, 600000, 40000), F); }
FMCRealmsTemplateList FMCRealmsClient::FetchTemplates(int32 Page, int32 PageSize, EMCRealmsWorldType Type, FMCRealmsFail& F)
{
	FMCRealmsTemplateList R; const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(Execute(Request(TEXT("GET"), Url(FString(TEXT("worlds/templates/")) + MCRealms_Name(Type), FString::Printf(TEXT("page=%d&pageSize=%d"), Page, PageSize))), F)); R.Total = 0; if (!O) return R; const TArray<TSharedPtr<FJsonValue>>* A = nullptr; const TSharedPtr<FJsonObject>* E = nullptr;
	if (O->TryGetArrayField(TEXT("templates"), A)) for (const TSharedPtr<FJsonValue>& V : *A) if (V && V->TryGetObject(E))
	{
		const FJsonObject& T = **E; FMCRealmsTemplate M; M.Id = MCRealmsJson_Str(T, TEXT("id")); M.Name = MCRealmsJson_Str(T, TEXT("name")); M.Version = MCRealmsJson_Str(T, TEXT("version")); M.Author = MCRealmsJson_Str(T, TEXT("author")); M.Link = MCRealmsJson_Str(T, TEXT("link")); M.Image = MCRealmsJson_Str(T, TEXT("image")); M.Trailer = MCRealmsJson_Str(T, TEXT("trailer")); M.RecommendedPlayers = MCRealmsJson_Str(T, TEXT("recommendedPlayers"));
		FString K; if (MCRealmsJson_Str(T, TEXT("type"), K)) { static const TCHAR* const Kinds[] = { TEXT("WORLD_TEMPLATE"), TEXT("MINIGAME"), TEXT("ADVENTUREMAP"), TEXT("EXPERIENCE"), TEXT("INSPIRATION") }; const int32 i = MCRealms_Index(Kinds, K, -1); if (i < 0) continue; M.Type = (EMCRealmsWorldType)i; } R.Templates.Add(M);
	}
	R.Page = (int32)MCRealmsJson_Long(*O, TEXT("page"), 0); R.Size = (int32)MCRealmsJson_Long(*O, TEXT("size"), 0); R.Total = (int32)MCRealmsJson_Long(*O, TEXT("total"), 0); return R;
}
bool FMCRealmsClient::PutIntoMinigameMode(int64 Id, const FString& Minigame, FMCRealmsFail& F) { return MCRealms_True(Execute(Request(TEXT("PUT"), Url(FString::Printf(TEXT("worlds/minigames/%s/%lld"), *Minigame, Id)), &GMCRealmsNoBody), F)); }
TSet<FString> FMCRealmsClient::Op(int64 Id, const FGuid& P, bool bOp, FMCRealmsFail& F) { TSet<FString> R; const FString U = Url(FString::Printf(TEXT("ops/%lld/%s"), Id, *MCRealms_Undashed(P))); const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(Execute(bOp ? Request(TEXT("POST"), U, &GMCRealmsNoBody) : Request(TEXT("DELETE"), U), F)); const TArray<TSharedPtr<FJsonValue>>* A = nullptr; if (O && O->TryGetArrayField(TEXT("ops"), A)) for (const TSharedPtr<FJsonValue>& V : *A) { FString S; if (V && V->TryGetString(S)) R.Add(S); } return R; }
bool FMCRealmsClient::Open(int64 Id, FMCRealmsFail& F) { return MCRealms_True(Execute(Request(TEXT("PUT"), Url(FString::Printf(TEXT("worlds/%lld/open"), Id)), &GMCRealmsNoBody), F)); }
bool FMCRealmsClient::Close(int64 Id, FMCRealmsFail& F) { return MCRealms_True(Execute(Request(TEXT("PUT"), Url(FString::Printf(TEXT("worlds/%lld/close"), Id)), &GMCRealmsNoBody), F)); }
bool FMCRealmsClient::ResetWithTemplate(int64 Id, const FString& Template, FMCRealmsFail& F) { const FString B = MCRealmsJson_Write([&](FMCRealmsWriter& W) { W.WriteObjectStart(); W.WriteValue(TEXT("worldTemplateId"), FCString::Atoi64(*Template)); W.WriteValue(TEXT("levelType"), -1); W.WriteValue(TEXT("generateStructures"), false); W.WriteArrayStart(TEXT("experiments")); W.WriteArrayEnd(); W.WriteObjectEnd(); }); return MCRealms_True(Execute(Request(TEXT("POST"), Url(FString::Printf(TEXT("worlds/%lld/reset"), Id)), &B, 80000, 30000), F)); }
FMCRealmsSubscription FMCRealmsClient::SubscriptionFor(int64 Id, FMCRealmsFail& F) { FMCRealmsSubscription S; if (const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(Execute(Request(TEXT("GET"), Url(FString::Printf(TEXT("subscriptions/%lld"), Id))), F))) { S.StartMs = MCRealmsJson_Long(*O, TEXT("startDate"), 0); S.DaysLeft = (int32)MCRealmsJson_Long(*O, TEXT("daysLeft"), 0); S.bRecurring = MCRealmsJson_Str(*O, TEXT("subscriptionType")) == TEXT("RECURRING"); } return S; }
TArray<FMCRealmsPendingInvite> FMCRealmsClient::PendingInvites(FMCRealmsFail& F)
{
	TArray<FMCRealmsPendingInvite> R; const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(Execute(Request(TEXT("GET"), Url(TEXT("invites/pending"))), F)); const TArray<TSharedPtr<FJsonValue>>* A = nullptr; const TSharedPtr<FJsonObject>* E = nullptr; FScopeLock S(&GMCRealmsBlockedLock);
	if (O && O->TryGetArrayField(TEXT("invites"), A)) for (const TSharedPtr<FJsonValue>& V : *A) if (V && V->TryGetObject(E)) { FMCRealmsPendingInvite I; I.Id = MCRealmsJson_Str(**E, TEXT("invitationId")); I.RealmName = MCRealmsJson_Str(**E, TEXT("worldName")); I.OwnerName = MCRealmsJson_Str(**E, TEXT("worldOwnerName")); MCRealmsJson_Id(**E, TEXT("worldOwnerUuid"), I.OwnerId); I.DateMs = MCRealmsJson_Long(**E, TEXT("date"), 0); if (!GMCRealmsBlocked.Contains(I.OwnerId)) R.Add(I); } return R;
}
void FMCRealmsClient::AcceptInvitation(const FString& Id, FMCRealmsFail& F) { Execute(Request(TEXT("PUT"), Url(TEXT("invites/accept/") + Id), &GMCRealmsNoBody), F); }
void FMCRealmsClient::RejectInvitation(const FString& Id, FMCRealmsFail& F) { Execute(Request(TEXT("PUT"), Url(TEXT("invites/reject/") + Id), &GMCRealmsNoBody), F); }
FMCRealmsDownloadInfo FMCRealmsClient::RequestDownloadInfo(int64 Id, int32 SlotId, FMCRealmsFail& F)
{
	FMCRealmsDownloadInfo D; if (HasFlag(TEXT("download_v2")))
	{
		const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(Execute(ContentV2(FString::Printf(TEXT("api/v1.0/realms/%lld/slots/%d/download/latest"), Id, SlotId), TEXT("type=Vanilla"), FString()), F, true)); if (F) return D; const TSharedPtr<FJsonObject>* R = nullptr;
		if (O && O->TryGetObjectField(TEXT("result"), R) && MCRealmsJson_Str(**R, TEXT("status")) == TEXT("Ready") && MCRealmsJson_Str(**R, TEXT("downloadUrl"), D.Link)) { MCRealmsJson_Str(**R, TEXT("resourcePackUrl"), D.PackUrl); MCRealmsJson_Str(**R, TEXT("resourcePackHash"), D.PackHash); return D; }
		F.Set(FMCRealmsError::Custom(500, TEXT("mco.download.failed"))); return D;
	}
	if (const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(Execute(Request(TEXT("GET"), Url(FString::Printf(TEXT("worlds/%lld/slot/%d/download"), Id, SlotId))), F))) { MCRealmsJson_Str(*O, TEXT("downloadLink"), D.Link); MCRealmsJson_Str(*O, TEXT("resourcePackUrl"), D.PackUrl); MCRealmsJson_Str(*O, TEXT("resourcePackHash"), D.PackHash); } return D;
}
static TMap<int64, FString> GMCRealmsTokens; static FCriticalSection GMCRealmsTokensLock; // UploadTokenCache.java
void FMCRealmsClient::ForgetUploadToken(int64 Id) { FScopeLock S(&GMCRealmsTokensLock); GMCRealmsTokens.Remove(Id); }
FMCRealmsUploadInfo FMCRealmsClient::RequestUploadInfo(int64 Id, FMCRealmsFail& F)
{
	TMap<int64, FString>& Tokens = GMCRealmsTokens; FCriticalSection& Lock = GMCRealmsTokensLock; FString Old; { FScopeLock S(&Lock); if (const FString* T = Tokens.Find(Id)) Old = *T; }
	const FString B = MCRealmsJson_Write([&](FMCRealmsWriter& W) { W.WriteObjectStart(); if (!Old.IsEmpty()) W.WriteValue(TEXT("token"), Old); W.WriteObjectEnd(); }); FMCRealmsUploadInfo U; const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(Execute(Request(TEXT("PUT"), Url(FString::Printf(TEXT("worlds/%lld/backups/upload"), Id)), &B), F));
	FString E; if (!O || !MCRealmsJson_Str(*O, TEXT("uploadEndpoint"), E)) return U; const int32 Port = (int32)MCRealmsJson_Long(*O, TEXT("port"), -1);
	int32 Colon = 0; while (Colon < E.Len() && (FChar::IsAlnum(E[Colon]) || E[Colon] == '-' || E[Colon] == '+' || E[Colon] == '.')) ++Colon; if (!(Colon >= 2 && Colon < E.Len() && E[Colon] == ':' && FChar::IsAlpha(E[0]))) E = TEXT("http://") + E; // UploadInfo.assembleUri
	FString Scheme, Rest; E.Split(TEXT("://"), &Scheme, &Rest); int32 Slash = INDEX_NONE; Rest.FindChar('/', Slash); FString Host = Slash == INDEX_NONE ? Rest : Rest.Left(Slash); const FString Path = Slash == INDEX_NONE ? FString() : Rest.Mid(Slash); int32 At = INDEX_NONE, Own = -1; if (Host.FindLastChar(':', At) && Host.Mid(At + 1).IsNumeric()) { Own = FCString::Atoi(*Host.Mid(At + 1)); Host = Host.Left(At); } if (Host.IsEmpty()) return U;
	U.bValid = true; U.Endpoint = FString::Printf(TEXT("%s://%s:%d%s"), *Scheme, *Host, Port != -1 ? Port : Own != -1 ? Own : 8080, *Path); U.bWorldClosed = MCRealmsJson_Bool(*O, TEXT("worldClosed"), false); U.bToken = MCRealmsJson_Str(*O, TEXT("token"), U.Token); { FScopeLock S(&Lock); if (U.bToken) Tokens.Add(Id, U.Token); else Tokens.Remove(Id); } return U;
}
FString FMCRealmsClient::CreateUploadSession(int64 Id, int32 SlotId, const FString& Format, TSharedPtr<FMCRealmsCancel, ESPMode::ThreadSafe> Cancel, FMCRealmsFail& F) { const FString B = MCRealmsJson_Write([&](FMCRealmsWriter& W) { W.WriteObjectStart(); W.WriteValue(TEXT("archiveFormat"), Format); W.WriteObjectEnd(); }); FMCRealmsHttp Q = ContentV2(FString::Printf(TEXT("api/v1.0/realms/%lld/slots/%d/upload"), Id, SlotId), FString(), B); Q.Cancel = Cancel; return Execute(MoveTemp(Q), F, true); }
void FMCRealmsClient::AgreeToTos(FMCRealmsFail& F) { Execute(Request(TEXT("POST"), Url(TEXT("mco/tos/agreed")), &GMCRealmsNoBody), F); }
FString FMCRealmsClient::GetNews(FMCRealmsFail& F) { const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(Execute(Request(TEXT("GET"), Url(TEXT("mco/v1/news")), nullptr, 10000), F)); return O ? MCRealmsJson_Str(*O, TEXT("newsLink")) : FString(); }
void FMCRealmsClient::SendPingResults(const TArray<TPair<FString, int32>>& Pings, const TArray<int64>& Realms, FMCRealmsFail& F)
{
	const FString B = MCRealmsJson_Write([&](FMCRealmsWriter& W) { W.WriteObjectStart(); W.WriteArrayStart(TEXT("pingResults")); for (const TPair<FString, int32>& P : Pings) { W.WriteObjectStart(); W.WriteValue(TEXT("regionName"), P.Key); W.WriteValue(TEXT("ping"), P.Value); W.WriteObjectEnd(); } W.WriteArrayEnd(); W.WriteArrayStart(TEXT("worldIds")); for (const int64 R : Realms) W.WriteValue(R); W.WriteArrayEnd(); W.WriteObjectEnd(); }); Execute(Request(TEXT("POST"), Url(TEXT("regions/ping/stat")), &B), F);
}
bool FMCRealmsClient::TrialAvailable(FMCRealmsFail& F) { return MCRealms_True(Execute(Request(TEXT("GET"), Url(TEXT("trial"))), F)); }
void FMCRealmsClient::DeleteRealm(int64 Id, FMCRealmsFail& F) { Execute(Request(TEXT("DELETE"), Url(FString::Printf(TEXT("worlds/%lld"), Id))), F); }

// ---- worker threads ----
static TQueue<TUniqueFunction<void()>, EQueueMode::Mpsc> GMCRealmsAnswers;
void MCRealms_Post(TUniqueFunction<void()> Answer) { GMCRealmsAnswers.Enqueue(MoveTemp(Answer)); }
void MCRealms_Answers() { TUniqueFunction<void()> A; while (GMCRealmsAnswers.Dequeue(A)) A(); }
double MCRealms_NowMs() { return FPlatformTime::Seconds() * 1000.0; }

// ---- RealmsAvailability.java ----
TSharedRef<FMCRealmsAvailability> MCRealmsAvailability_Get()
{
	static TSharedPtr<FMCRealmsAvailability> Future; static FString For; const FString Now = MCAccount().AccessToken; if (Future && For == Now && !(Future->bDone && Future->Type == FMCRealmsAvailability::EType::UnexpectedError)) return Future.ToSharedRef();
	For = Now; const TSharedRef<FMCRealmsAvailability> A = MakeShared<FMCRealmsAvailability>(); Future = A; using ET = FMCRealmsAvailability::EType; if (!FMCRealmsClient::Get()->SignedIn()) { A->Type = ET::AuthenticationError; A->bDone = true; return A; }
	MCRealms_Call<int32>([](FMCRealmsClient& C, FMCRealmsFail& F) { const EMCRealmsCompatible V = C.ClientCompatible(F); if (F) return 0; if (V != EMCRealmsCompatible::Compatible) return (int32)ET::IncompatibleClient; const bool bConsent = C.HasParentalConsent(F); return (int32)(bConsent ? ET::Success : ET::NeedsParentalConsent); },
		[A](int32& T, FMCRealmsFail& F) { if (F) { UE_LOG(LogMCUnreal, Warning, TEXT("REALMS: Couldn't connect to realms: %s"), *F.Error.LogMessage()); A->Type = F.Error.ErrorCode() == 401 ? ET::AuthenticationError : ET::UnexpectedError; A->Fail = F; } else A->Type = (ET)T; A->bDone = true; });
	return A;
}

// ---- RealmsPersistence, RealmsNewsManager, RealmsDataFetcher ----
static FString MCRealmsStored_File() { return FPaths::ProjectSavedDir() / TEXT("realms_persistence.json"); }
FMCRealmsStored MCRealmsStored_Read() { FMCRealmsStored D; FString S; if (FFileHelper::LoadFileToString(S, *MCRealmsStored_File(), FFileHelper::EHashOptions::None, FILEREAD_Silent)) if (const TSharedPtr<FJsonObject> O = MCRealmsJson_Object(S)) { D.NewsLink = MCRealmsJson_Str(*O, TEXT("newsLink")); D.bUnreadNews = MCRealmsJson_Bool(*O, TEXT("hasUnreadNews"), false); } return D; }
void MCRealmsStored_Write(const FMCRealmsStored& D) { FFileHelper::SaveStringToFile(MCRealmsJson_Write([&](FMCRealmsWriter& W) { W.WriteObjectStart(); if (!D.NewsLink.IsEmpty()) W.WriteValue(TEXT("newsLink"), D.NewsLink); W.WriteValue(TEXT("hasUnreadNews"), D.bUnreadNews); W.WriteObjectEnd(); }), *MCRealmsStored_File(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM); }
void FMCRealmsData::UpdateUnreadNews(const FString& Link) { FMCRealmsStored D = MCRealmsStored_Read(); if (!Link.IsEmpty() && !Link.Equals(D.NewsLink, ESearchCase::CaseSensitive)) { D.NewsLink = Link; D.bUnreadNews = true; MCRealmsStored_Write(D); } bUnreadNews = D.bUnreadNews; NewsLink = D.NewsLink; }
FMCRealmsData& FMCRealmsData::Get()
{
	static FMCRealmsData D; static bool bMade = false; if (bMade) return D; bMade = true; const FMCRealmsStored S = MCRealmsStored_Read(); D.bUnreadNews = S.bUnreadNews; D.NewsLink = S.NewsLink;
	D.ServerList.Period = 60000; D.ServerList.Updater = [](FMCRealmsClient& C, FMCRealmsFail& F) { return C.ListRealms(F); }; D.PendingInvites.Period = 10000; D.PendingInvites.MaxBackoff = 360; D.PendingInvites.Updater = [](FMCRealmsClient& C, FMCRealmsFail& F) { return C.PendingInvites(F).Num(); };
	D.Trial.Period = 60000; D.Trial.MaxBackoff = 60; D.Trial.Updater = [](FMCRealmsClient& C, FMCRealmsFail& F) { return C.TrialAvailable(F); }; D.News.Period = 300000; D.News.Updater = [](FMCRealmsClient& C, FMCRealmsFail& F) { return C.GetNews(F); };
	D.Notifications.Period = 300000; D.Notifications.Updater = [](FMCRealmsClient& C, FMCRealmsFail& F) { return C.GetNotifications(F); }; D.OnlinePlayers.Period = 10000; D.OnlinePlayers.Updater = [](FMCRealmsClient& C, FMCRealmsFail& F) { return C.GetLiveStats(F); }; return D;
}

// ---- Ping.java: five connections to port 80 of each region's address, a failed one counts 700 ms ----
static int32 MCRealms_PingHost(const TCHAR* Host)
{
	ISocketSubsystem* const SS = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM); double Sum = 0; for (int32 i = 0; i < 5; ++i)
	{
		bool bOk = false; const FAddressInfoResult Info = SS->GetAddressInfo(Host, nullptr, EAddressInfoFlags::Default, NAME_None, ESocketType::SOCKTYPE_Streaming); const double T = MCRealms_NowMs();
		if (Info.ReturnCode == SE_NO_ERROR && Info.Results.Num()) { const TSharedRef<FInternetAddr> A = Info.Results[0].Address; A->SetPort(80); if (FSocket* S = SS->CreateSocket(NAME_Stream, TEXT("MCRealmsPing"), A->GetProtocolType())) { S->SetNonBlocking(true); S->Connect(*A); bOk = S->Wait(ESocketWaitConditions::WaitForWrite, FTimespan::FromMilliseconds(700)) && S->GetConnectionState() == SCS_Connected; S->Close(); SS->DestroySocket(S); } } Sum += bOk ? MCRealms_NowMs() - T : 700;
	}
	return (int32)(Sum / 5.0);
}
TArray<TPair<FString, int32>> MCRealms_PingAllRegions(bool bLocal)
{
	static const TCHAR* const Names[] = { TEXT("us-east-1"), TEXT("us-west-2"), TEXT("us-west-1"), TEXT("eu-west-1"), TEXT("ap-southeast-1"), TEXT("ap-southeast-2"), TEXT("ap-northeast-1"), TEXT("sa-east-1") }; TArray<TPair<FString, int32>> R;
	if (bLocal) { for (const TCHAR* N : Names) R.Emplace(N, 1); return R; } // -mcrealmshost: nothing leaves this computer
	for (const TCHAR* N : Names) MCRealms_PingHost(*FString::Printf(TEXT("ec2.%s.amazonaws.com"), N)); for (const TCHAR* N : Names) R.Emplace(N, MCRealms_PingHost(*FString::Printf(TEXT("ec2.%s.amazonaws.com"), N))); R.StableSort([](const TPair<FString, int32>& A, const TPair<FString, int32>& B) { return A.Value < B.Value; }); return R;
}
