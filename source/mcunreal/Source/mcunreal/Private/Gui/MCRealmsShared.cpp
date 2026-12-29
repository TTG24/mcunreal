// MCRealmsShared.cpp: the small things all Realms screens use: RealmsUtil.java, RealmsTextureManager.java, TextRenderingUtils.java, the static texts of
// RealmsMainScreen.java and CommonLinks.extendRealms.
#include "Gui/MCRealmsScreens.h"
#include "Entity/MCSkins.h"
#include "Gui/MCGuiDraw.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "MCUnreal.h"
#include "Misc/Base64.h"
#include "Render/MCTextureUtil.h"

// ---- RealmsUtil.java ----
FMCRichText Rlm_Age(int64 Ms) // convertToAgePresentation :28-46
{
	if (Ms < 0) return Rlm_T(TEXT("mco.util.time.now")); const int64 S = Ms / 1000; const auto T = [](const TCHAR* Key, int64 N) { return Rlm_T(Key, { LexToString(N) }); };
	return S < 60 ? T(TEXT("mco.time.secondsAgo"), S) : S < 3600 ? T(TEXT("mco.time.minutesAgo"), S / 60) : S < 86400 ? T(TEXT("mco.time.hoursAgo"), S / 3600) : T(TEXT("mco.time.daysAgo"), S / 86400);
}
int64 Rlm_UtcMs() { return (FDateTime::UtcNow() - FDateTime::FromUnixTimestamp(0)).GetTicks() / ETimespan::TicksPerMillisecond; }
FMCRichText Rlm_AgeFrom(int64 InstantMs) { return Rlm_Age(Rlm_UtcMs() - InstantMs); } // :48-50
FString Rlm_LocalDate(int64 InstantMs, bool bWithTime) // Util.localizedDateFormatter(SHORT) is ofLocalizedDateTime: date and time (Util.java:516)
{
	const FDateTime Utc = FDateTime::FromUnixTimestamp(0) + FTimespan(InstantMs * ETimespan::TicksPerMillisecond); const FCulturePtr C = FInternationalization::Get().GetCulture(FPlatformMisc::GetDefaultLocale());
	return (bWithTime ? FText::AsDateTime(Utc, EDateTimeStyle::Short, EDateTimeStyle::Short, FString(), C) : FText::AsDate(Utc, EDateTimeStyle::Short, FString(), C)).ToString(); // an empty time zone = the one of this computer
}
void Rlm_PlayerFace(FRlmG& G, int32 X, int32 Y, int32 Size, const FGuid& Player) // extractPlayerFace :52-54, ResolvableProfile.createUnresolved(id)
{
	FMCProfile P; P.Id = Player; P.bId = true; const FString Skin = Player.IsValid() ? MCSkin_Head(P) : TEXT("mob/") + MCEntity_DefaultSkin(Player);
	G.L.Texture(TEXT("head:") + Skin, X, Y, 8, 8, Size, Size, 64, 64); G.L.Texture(TEXT("hat:") + Skin, X, Y, 40, 8, Size, Size, 64, 64); // PlayerFaceExtractor.java
}

// ---- RealmsTextureManager.java ----
FString Rlm_TemplateTexture(const FString& Id, const FString& Image, bool bImage) // worldTemplate :14-28
{
	const FString Isles = TEXT("textures/gui/presets/isles.png"); if (!bImage) return Isles; static TMap<FString, TPair<FString, FString>> Known; // id -> the encoded picture and its name
	if (const TPair<FString, FString>* K = Known.Find(Id)) if (K->Key.Equals(Image, ESearchCase::CaseSensitive)) return K->Value;
	FString Name = TEXT("realms_dynamic_"); for (const TCHAR C : Id) if (FChar::IsAlnum(C) || C == '-' || C == '_') Name += C; else Name += FString::Printf(TEXT("_%04x"), (uint32)C);
	TArray<uint8> Png, Px; int32 W = 0, H = 0; if (FBase64::Decode(Image, Png) && MCDecodePngToBGRA(Png, W, H, Px) && W > 0 && H > 0 && Px.Num() >= W * H * 4) { TArray<FColor> C; C.SetNumUninitialized(W * H); FMemory::Memcpy(C.GetData(), Px.GetData(), (SIZE_T)W * H * 4); MCGui_SetPicture(Name, W, H, C); }
	else { UE_LOG(LogMCUnreal, Warning, TEXT("REALMS: the picture of the template %s cannot be read"), *Id); Name = Isles; } // Java draws its missing texture here
	Known.Add(Id, { Image, Name }); return Name;
}
TSharedRef<FRlmImage> Rlm_Logo() { return MakeShared<FRlmImage>(128, 34, TEXT("textures/gui/title/realms.png"), false, 128, 64); } // RealmsScreen.java:32-34

// ---- RealmsMainScreen.java :680-690 ----
FMCRichText Rlm_VersionText(const FString& Version, bool bCompatible) { return Rlm_VersionColor(Version, bCompatible ? -8355712 : -2142128); }
FMCRichText Rlm_VersionColor(const FString& Version, int32 Color) { return Version.TrimStartAndEnd().IsEmpty() ? FMCRichText() : Rlm_Color(Rlm_Lit(Version), Color); }
FMCRichText Rlm_GameModeText(int32 GameMode, bool bHardcore)
{
	static const TCHAR* const Keys[] = { TEXT("gameMode.survival"), TEXT("gameMode.creative"), TEXT("gameMode.adventure"), TEXT("gameMode.spectator") }; // GameType.getLongDisplayName; byId gives survival for others
	return bHardcore ? Rlm_Color(Rlm_T(TEXT("gameMode.hardcore")), -65536) : Rlm_T(Keys[GameMode >= 0 && GameMode < 4 ? GameMode : 0]);
}

// ---- CommonLinks.java :34-45 ----
FString Rlm_ExtendUrl(const FString& SubscriptionId, const FGuid& Profile, bool bTrial)
{
	const FString Url = TEXT("https://aka.ms/ExtendJavaRealms"); return SubscriptionId.IsEmpty() ? Url : Url + TEXT("?subscriptionId=") + SubscriptionId + TEXT("&profileId=") + Profile.ToString(EGuidFormats::Digits).ToLower() + (bTrial ? TEXT("&ref=expiredTrial") : TEXT(""));
}

// ---- TextRenderingUtils.java ----
TArray<FRlmTextLine> Rlm_Decompose(const FString& Text, const TArray<FRlmSegment>& Links)
{
	TArray<FString> Lines; Text.ParseIntoArray(Lines, TEXT("\n"), false); while (Lines.Num() > 1 && Lines.Last().IsEmpty()) Lines.Pop(); if (!Lines.Num()) Lines.Add(FString()); // String.split drops the empty ones at the end
	const FString Mark = TEXT("%link"); int32 Next = 0; TArray<FRlmTextLine> R; for (const FString& L : Lines)
	{
		FRlmTextLine Out; int32 From = 0, At; while ((At = L.Find(Mark, ESearchCase::CaseSensitive, ESearchDir::FromStart, From)) != INDEX_NONE) { if (At > From) Out.Add({ L.Mid(From, At - From), FString() }); if (Links.IsValidIndex(Next)) Out.Add(Links[Next]); ++Next; From = At + Mark.Len(); }
		if (From < L.Len()) Out.Add({ L.Mid(From), FString() }); R.Add(MoveTemp(Out));
	}
	return R;
}
