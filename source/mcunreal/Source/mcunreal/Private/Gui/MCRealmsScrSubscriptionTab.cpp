// How long a Realm still runs.
#include "Gui/MCChat.h"
#include "Gui/MCRealmsPage.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Net/MCAccount.h"

namespace RlmTime
{
constexpr int32 Wide = 200; FMCRichText Say(const FString& Key, const TArray<FString>& Args = {}) { return Rlm_T(*(TEXT("mco.configure.world.subscription.") + Key), Args); }
FString Since(int64 Ms) { return FText::AsDateTime(FDateTime::FromUnixTimestamp(Ms / 1000), EDateTimeStyle::Medium, EDateTimeStyle::Medium, FString(), FInternationalization::Get().GetCulture(FPlatformMisc::GetDefaultLocale())).ToString(); }
FString Left(int32 Days, bool bOver) { const int32 M = Days / 30, D = Days % 30; return MCTextString(Days < 0 && bOver ? Say(TEXT("expired")) : Days <= 1 ? Say(TEXT("less_than_a_day")) : M && D ? Say(TEXT("remaining.months.days"), { LexToString(M), LexToString(D) }) : M ? Say(TEXT("remaining.months"), { LexToString(M) }) : Say(TEXT("remaining.days"), { LexToString(D) })); }
struct FTab final : FRlmConfigTab
{
	FRlmConfigureRef Configure; FMCRealmsServerRef Server; FString From, Rest; TSharedPtr<FRlmButton> Delete; TSharedPtr<FRlmFocusText> Info;
	FTab(FRlmConfigureRef C, FMCRealmsServerRef S, const FMCRealmsSubscription& Sub) : Configure(C), Server(S), From(Since(Sub.StartMs)), Rest(Left(Sub.DaysLeft, S->bExpired))
	{
		Layout->RowGap = 6; FRlmRows R(Layout, 1); auto Pair = [&R](const FMCRichText& Name, const FString& V) { R.Add(MakeShared<FRlmString>(Wide, 9, Name)); R.Add(MakeShared<FRlmString>(Wide, 9, Rlm_Color(Rlm_Lit(V), 0xAAAAAA))); R.Add(MakeShared<FRlmSpacer>(0, 2)); }; auto Button = [&R](const FMCRichText& T, TFunction<void()> Do) { TSharedRef<FRlmButton> B = R.Add(Rlm_Button(T, MoveTemp(Do), Wide)); R.Add(MakeShared<FRlmSpacer>(0, 2)); return B; }; Pair(Say(TEXT("start")), From); Pair(Say(Sub.bRecurring ? TEXT("recurring.daysleft") : TEXT("timeleft")), Rest);
		Button(Say(TEXT("extend")), [this, Id = S->SubscriptionId] { FRlmConfirmLink::Now(Configure, Rlm_ExtendUrl(Id, MCAccount().Id, false)); }); Delete = Button(Rlm_T(TEXT("mco.configure.world.delete.button")), [this] { Rlm_SetScreen(RlmPopup_Warning(Configure, Rlm_T(TEXT("mco.configure.world.delete.question.line1")), [this](FRlmPopup&) { Remove(); })); }); Info = R.Add(MakeShared<FRlmFocusText>(Say(TEXT("recurring.info")), 4, Wide), 1, FRlmCell().Center()); UpdateData(S);
	}
	void UpdateData(FMCRealmsServerRef S) override { Server = S; Delete->bActive = S->bExpired; Layout->Arrange(); } FString ExtraNarration() override { return FString::Join(TArray<FString>{ MCTextString(Say(TEXT("tab"))), MCTextString(Say(TEXT("start"))), From, MCTextString(Say(TEXT("timeleft"))), Rest }, TEXT("\n")); }
	void Remove() { MCRealms_CallVoid([Id = Server->Id](FMCRealmsClient& C, FMCRealmsFail& F) { C.DeleteRealm(Id, F); }, [To = Configure](FMCRealmsFail& F) { if (GMCBootState != EMCBootState::Menu) return; if (F) UE_LOG(LogMCUnreal, Error, TEXT("Realms: could not delete it: %s"), *F.Error.LogMessage()); Rlm_SetScreen(F ? RlmScr_Error(F, To->LastScreen) : To->LastScreen); }); Rlm_SetScreen(Configure); }
};
}
FRlmConfigTabRef RlmTab_Subscription(FRlmConfigureRef Configure, FMCRealmsServerRef S, const FMCRealmsSubscription& Sub) { return MakeShared<RlmTime::FTab>(MoveTemp(Configure), MoveTemp(S), Sub); }
