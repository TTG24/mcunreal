#include "Player/MCRegionalNotices.h"
#include "Dom/JsonObject.h"
#include "Gui/MCGuiOps.h"  // MCPlainText
#include "Gui/MCHud.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCPackAtlas.h" // MCPackRes_Get
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"

namespace
{
	struct FRegionalNotice { int64 Delay = 0, Period = 0; FString Title, Message; };

	FString RegionalCountry() // Locale.getDefault().getISO3Country(): the display language, with the region of the user when both are the same language
	{
		const LCID User = ::GetUserDefaultLCID(); LCID Use = MAKELCID(::GetUserDefaultUILanguage(), SORT_DEFAULT);
		if (PRIMARYLANGID(LANGIDFROMLCID(User)) == PRIMARYLANGID(LANGIDFROMLCID(Use))) Use = User;
		WCHAR N[16] = {}; return ::GetLocaleInfoW(Use, LOCALE_SISO3166CTRYNAME2, N, 16) > 0 ? FString(N) : FString();
	}
	int64 RegionalGcd(int64 A, int64 B) { while (B) { const int64 T = A % B; A = B; B = T; } return FMath::Abs(A); }
}

void MCRegionalNotices_Tick()
{
	static TArray<FRegionalNotice> Notices; static int64 Period = 0, Elapsed = 0; static double Next = 0; static bool bRead = false;
	if (!bRead)
	{
		bRead = true; FString Text; TArray<uint8> Pk; TSharedPtr<FJsonObject> Root;
		if (MCPackRes_Get(TEXT("minecraft:regional_compliancies.json"), Pk)) Text = FString::ConstructFromPtrSize((const UTF8CHAR*)Pk.GetData(), Pk.Num());
		else FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/texts/regional_compliancies.json")));
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr; const FString Country = RegionalCountry();
		if (Country.IsEmpty() || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root || !Root->TryGetArrayField(Country, List)) return;
		for (const TSharedPtr<FJsonValue>& V : *List)
		{
			const TSharedPtr<FJsonObject>* O = nullptr; if (!V->TryGetObject(O)) return;
			FRegionalNotice N; (*O)->TryGetNumberField(TEXT("delay"), N.Delay); if (!(*O)->TryGetNumberField(TEXT("period"), N.Period) || !(*O)->TryGetStringField(TEXT("title"), N.Title) || !(*O)->TryGetStringField(TEXT("message"), N.Message) || N.Period <= 0) { Notices.Reset(); return; }
			Notices.Add(MoveTemp(N));
		}
		if (!Notices.Num()) return;
		int64 Delay = MAX_int64; for (const FRegionalNotice& N : Notices) Delay = FMath::Min(Delay, N.Delay); // calculateInitialDelay
		for (const FRegionalNotice& N : Notices) Period = RegionalGcd(Period, RegionalGcd(N.Delay - Delay, N.Period)); // calculateOptimalPeriod
		Elapsed = Delay; Next = FPlatformTime::Seconds() + Delay * 60.0;
	}
	if (!Notices.Num() || Period <= 0) return;
	while (FPlatformTime::Seconds() >= Next) // NotificationTask.run at a fixed rate
	{
		Next += Period * 60.0; const int64 Current = Elapsed, After = Elapsed += Period;
		for (const FRegionalNotice& N : Notices) if (Current >= N.Delay && Current / N.Period != After / N.Period)
		{
			const auto Line = [&](const FString& Key) { return MCPlainText(MCLang(*Key).Replace(TEXT("%s"), *FString::Printf(TEXT("%lld"), Current / N.Period))); };
			GMCHud.Toasts.AddSystemToast(MCToastId::PeriodicNotification, Line(N.Title), Line(N.Message), -1.0); break;
		}
	}
}
