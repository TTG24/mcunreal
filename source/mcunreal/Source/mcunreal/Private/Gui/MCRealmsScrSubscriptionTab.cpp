// MCRealmsScrSubscriptionTab.cpp: RealmsSubscriptionTab.java (RST), the subscription tab of RealmsConfigureWorldScreen, and dto/Subscription.java (Sub) for the texts.
#include "Gui/MCRealmsScreens.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Gui/MCChat.h" // GMCBootState
#include "MCUnreal.h"
#include "Net/MCAccount.h"

// RealmsMainScreen.isSnapshot() (:183-185, SNAPSHOT && snapshotToggle): MCRealmsMain.cpp:2-3 — 26.4 is a release, so it is always false in this port.
static bool RlmX_SubscriptionTab_IsSnapshot() { return false; }
static FMCRichText RlmX_SubscriptionTab_Gray(const FMCRichText& T) { return Rlm_Color(T, 0xAAAAAA); } // withStyle(ChatFormatting.GRAY) (RST:37-39) = 11184810

// localPresentation (RST:105-108): Util.localizedDateFormatter(FormatStyle.MEDIUM) is ofLocalizedDateTime (Util.java:516-518), the computer's zone, literal + GRAY
static FMCRichText RlmX_SubscriptionTab_LocalPresentation(int64 Ms)
{
	const FDateTime Utc = FDateTime::FromUnixTimestamp(0) + FTimespan(Ms * ETimespan::TicksPerMillisecond);
	const FCulturePtr Culture = FInternationalization::Get().GetCulture(FPlatformMisc::GetDefaultLocale());
	return RlmX_SubscriptionTab_Gray(Rlm_Lit(FText::AsDateTime(Utc, EDateTimeStyle::Medium, EDateTimeStyle::Medium, FString(), Culture).ToString()));
}

struct FRlmX_SubscriptionTab_Tab : FRlmConfigTab // RealmsSubscriptionTab extends GridLayoutTab implements RealmsConfigurationTab (RST:29)
{
	FRlmConfigureRef Configure; FMCRealmsServerRef Server; TSharedPtr<FRlmButton> DeleteButton; TSharedPtr<FRlmFocusText> Info; FMCRichText StartDate, DaysLeft; // :41-47
	FMCRichText DaysLeftPresentation(int32 InDays); // :110-130
	void DeleteRealm(); // :96-103
	FRlmX_SubscriptionTab_Tab(FRlmConfigureRef InConfigure, FMCRealmsServerRef InServer, const FMCRealmsSubscription& Sub) : Configure(InConfigure), Server(InServer)
	{
		StartDate = RlmX_SubscriptionTab_LocalPresentation(Sub.StartMs);                                       // :55 localPresentation(subscription.startDate())
		DaysLeft = DaysLeftPresentation(Sub.DaysLeft);                                                         // :56
		Layout->RowGap = 6;                                                                                    // :57 rowSpacing(6), DEFAULT_SPACING (:32)
		FRlmRows Rows(Layout, 1);                                                                              // :57 createRowHelper(1)
		Rows.Add(MakeShared<FRlmString>(200, 9, Rlm_T(TEXT("mco.configure.world.subscription.start"))));       // :59 SUBSCRIPTION_START_LABEL (:34), DEFAULT_COMPONENT_WIDTH 200 (:30)
		Rows.Add(MakeShared<FRlmString>(200, 9, StartDate));                                                   // :60
		Rows.Add(MakeShared<FRlmSpacer>(0, 2));                                                                // :61 SpacerElement.height(2), EXTRA_SPACING (:31)
		const FMCRichText DaysLabel = Sub.bRecurring ? Rlm_T(TEXT("mco.configure.world.subscription.recurring.daysleft")) : Rlm_T(TEXT("mco.configure.world.subscription.timeleft")); // :62 (:35-36)
		Rows.Add(MakeShared<FRlmString>(200, 9, DaysLabel));                                                   // :63
		Rows.Add(MakeShared<FRlmString>(200, 9, DaysLeft));                                                    // :64
		Rows.Add(MakeShared<FRlmSpacer>(0, 2));                                                                // :65
		const FMCRealmsServerRef LinkServer = InServer;                                                        // :70 the button reads the constructor parameter, not the field
		Rows.Add(MakeShared<FRlmButton>(Rlm_T(TEXT("mco.configure.world.subscription.extend")), [this, LinkServer] { FRlmConfirmLink::Now(Configure, Rlm_ExtendUrl(LinkServer->SubscriptionId, MCAccount().Id, false)); }, 200, 20)); // :66-75 ConfirmLinkScreen.confirmLinkNow is trusted (ConfirmLinkScreen.java:85-87), ExtensionReference.NONE adds no ref (CommonLinks.java:41-44), read as in MCRealmsMain.cpp:160
		Rows.Add(MakeShared<FRlmSpacer>(0, 2));                                                                // :76
		DeleteButton = Rows.Add(MakeShared<FRlmButton>(Rlm_T(TEXT("mco.configure.world.delete.button")), [this] { Rlm_SetScreen(RlmPopup_Warning(Configure, Rlm_T(TEXT("mco.configure.world.delete.question.line1")), [this](FRlmPopup&) { DeleteRealm(); })); }, 200, 20)); // :77-87 warningPopupScreen (RealmsPopups.java:32-38)
		Rows.Add(MakeShared<FRlmSpacer>(0, 2));                                                                // :88
		const TSharedRef<FRlmFocusText> Text = MakeShared<FRlmFocusText>(Rlm_Lit(TEXT("")), 4, 200);           // :89-91 builder(Component.empty()).maxWidth(200), padding 4 (FTW:16,185)
		Rows.Add(Text, 1, FRlmCell().Center());                                                                // :90-91 LayoutSettings.defaults().alignHorizontallyCenter()
		Info = Text; Info->bCentered = false;                                                                  // :92 setCentered(false)
		UpdateData(Server);                                                                                    // :93
	}

	virtual void UpdateData(FMCRealmsServerRef S) override // :132-144
	{
		Server = S;                                                                                                            // :134
		const bool bSnapshotWorld = RlmX_SubscriptionTab_IsSnapshot() && !S->ParentWorldName.IsEmpty();                       // :135 RealmsMainScreen.isSnapshot() && serverData.parentWorldName != null
		DeleteButton->bActive = S->bExpired;                                                                                   // :136
		Info->SetMsg(bSnapshotWorld ? Rlm_T(TEXT("mco.snapshot.subscription.info"), { S->ParentWorldName }) : Rlm_T(TEXT("mco.configure.world.subscription.recurring.info"))); // :137-141 RECURRING_INFO (:40)
		Layout->Arrange();                                                                                                     // :143 arrangeElements
	}

	virtual FString ExtraNarration() override // :146-149 getTabExtraNarration: joinLines(TITLE, start label, startDate, time-left label, daysLeft) (Tab.java:11, TabButton.java:23)
	{
		TArray<FString> Parts;                                                                                               // joinLines joins with NEW_LINE (CommonComponents.java:79-85)
		Parts.Add(MCTextString(Rlm_T(TEXT("mco.configure.world.subscription.tab"))));                                        // TITLE (:33)
		Parts.Add(MCTextString(Rlm_T(TEXT("mco.configure.world.subscription.start"))));                                      // SUBSCRIPTION_START_LABEL (:34)
		Parts.Add(MCTextString(StartDate));                                                                                  // :148
		Parts.Add(MCTextString(Rlm_T(TEXT("mco.configure.world.subscription.timeleft"))));                                   // TIME_LEFT_LABEL (:35)
		Parts.Add(MCTextString(DaysLeft));                                                                                   // :148
		return FString::Join(Parts, TEXT("\n"));
	}
};

// daysLeftPresentation (RST:110-130): the expired check reads this.serverData, which the constructor has set to its parameter (:47,56)
FMCRichText FRlmX_SubscriptionTab_Tab::DaysLeftPresentation(int32 InDays)
{
	if (InDays < 0 && Server->bExpired) return RlmX_SubscriptionTab_Gray(Rlm_T(TEXT("mco.configure.world.subscription.expired")));                 // :111-112 SUBSCRIPTION_EXPIRED_TEXT (:37)
	if (InDays <= 1) return RlmX_SubscriptionTab_Gray(Rlm_T(TEXT("mco.configure.world.subscription.less_than_a_day")));                            // :113-114 SUBSCRIPTION_LESS_THAN_A_DAY_TEXT (:38-39)
	const int32 Months = InDays / 30, Days = InDays % 30;                                                                                          // :116-117 int division and % truncate
	const bool bMonths = Months > 0, bDays = Days > 0;                                                                                             // :118-119
	if (bMonths && bDays) return RlmX_SubscriptionTab_Gray(Rlm_T(TEXT("mco.configure.world.subscription.remaining.months.days"), { LexToString(Months), LexToString(Days) })); // :120-121
	if (bMonths) return RlmX_SubscriptionTab_Gray(Rlm_T(TEXT("mco.configure.world.subscription.remaining.months"), { LexToString(Months) }));      // :122-123
	return bDays ? RlmX_SubscriptionTab_Gray(Rlm_T(TEXT("mco.configure.world.subscription.remaining.days"), { LexToString(Days) })) : Rlm_Lit(TEXT("")); // :125-127 Component.empty()
}

// deleteRealm (RST:96-103): runAsync + openScreenAndLogOnFailure(createErrorScreen, "Couldn't delete world") (RealmsUtil.java:76-87), thenRunAsync opens the last screen (RCW:153-155)
void FRlmX_SubscriptionTab_Tab::DeleteRealm()
{
	const FRlmConfigureRef Screen = Configure;                                                                                                   // :98 the configurationScreen field
	MCRealms_CallVoid([Id = Server->Id](FMCRealmsClient& C, FMCRealmsFail& F) { C.DeleteRealm(Id, F); }, [Screen](FMCRealmsFail& F)                 // :97-101, the Id is read when posted, as in MCRealmsMain.cpp:166
	{
		if (GMCBootState != EMCBootState::Menu) return; // the menu was left; whatever Realms screen is open now, Java goes on (the executor is the game, not the screen)
		if (F) { UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Couldn't delete world: %s"), *F.Error.LogMessage()); Rlm_SetScreen(RlmScr_Error(F, Screen->LastScreen)); return; } // :99 the failure opens the error screen, thenRunAsync does not run
		Rlm_SetScreen(Screen->LastScreen);                                                                                                        // :101 setScreen(getLastScreen())
	});
	Rlm_SetScreen(Screen);                                                                                                                        // :102 setScreen(configurationScreen)
}

FRlmConfigTabRef RlmTab_Subscription(FRlmConfigureRef Configure, FMCRealmsServerRef S, const FMCRealmsSubscription& Sub) { return MakeShared<FRlmX_SubscriptionTab_Tab>(MoveTemp(Configure), MoveTemp(S), Sub); }