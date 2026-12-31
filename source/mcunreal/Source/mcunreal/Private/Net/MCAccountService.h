// The services behind the player's account: a list of their addresses that is fetched once a day, and questions to them. Everything comes back on the game thread.
#pragma once
#include "CoreMinimal.h"
class FJsonObject;

namespace MCAccountService
{
	struct FAnswer { int32 Code = 0; bool bNoAddress = false, bUnreadable = false; TSharedPtr<FJsonObject> Json; FString Stamp; double Again = 0; bool Ok() const { return Code >= 200 && Code < 400 && !bUnreadable; } }; // Code 0: nobody answered; Stamp: names this state of things, with it the service may say "nothing new" (304); Again: seconds after which one should ask again, 0: it did not say
	using FThen = TFunction<void(const FAnswer&)>;
	void Ask(const TCHAR* Verb, const FString& What, const FString& Body, const FString& Stamp, FThen Then); // What: of the player's services
	void Address(const FString& Of, TFunction<void(const FString&)> Then);                                    // "service/point"; empty: there is none
	bool IsSafeSocket(const FString& Url); bool IsOn();                                                       // only encrypted ones, in a test only to this computer; tests that name no service of their own never ask the real one
}
