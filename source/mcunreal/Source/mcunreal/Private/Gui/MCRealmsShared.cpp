#include "Gui/MCRealmsScreens.h"
#include "Entity/MCSkins.h"
#include "Gui/MCGuiDraw.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "MCUnreal.h"
#include "Misc/Base64.h"
#include "Misc/SecureHash.h"
#include "Render/MCTextureUtil.h"

FMCRichText Rlm_Age(int64 Ms) // how long ago
{
	struct FUnit { const TCHAR* Name; int64 Seconds; }; static const FUnit Units[] = { { TEXT("days"), 86400 }, { TEXT("hours"), 3600 }, { TEXT("minutes"), 60 }, { TEXT("seconds"), 1 } }; if (Ms < 0) return Rlm_T(TEXT("mco.util.time.now")); const FUnit* U = Units; while (U->Seconds > 1 && Ms / 1000 < U->Seconds) ++U; return Rlm_T(*FString::Printf(TEXT("mco.time.%sAgo"), U->Name), { LexToString(Ms / 1000 / U->Seconds) });
}
int64 Rlm_UtcMs() { return (FDateTime::UtcNow() - FDateTime::FromUnixTimestamp(0)).GetTicks() / ETimespan::TicksPerMillisecond; }
FMCRichText Rlm_AgeFrom(int64 InstantMs) { return Rlm_Age(Rlm_UtcMs() - InstantMs); }
FString Rlm_LocalDate(int64 Ms, bool bWithTime) // as this computer writes dates, by its own clock
{
	const FCulturePtr Here = FInternationalization::Get().GetCulture(FPlatformMisc::GetDefaultLocale()); const FDateTime T = FDateTime::FromUnixTimestamp(Ms / 1000); constexpr auto Short = EDateTimeStyle::Short; return bWithTime ? FText::AsDateTime(T, Short, Short, FString(), Here).ToString() : FText::AsDate(T, Short, FString(), Here).ToString();
}
void Rlm_PlayerFace(FRlmG& G, int32 X, int32 Y, int32 Size, const FGuid& Player)
{
	FString Skin = TEXT("mob/") + MCEntity_DefaultSkin(Player); if (Player.IsValid()) { FMCProfile Of; Of.Id = Player; Of.bId = true; Skin = MCSkin_Head(Of); } for (const bool bHat : { false, true }) G.L.Texture((bHat ? TEXT("hat:") : TEXT("head:")) + Skin, X, Y, bHat ? 40 : 8, 8, Size, Size, 64, 64);
}

FString Rlm_TemplateTexture(const FString& Id, const FString& Encoded, bool bImage)
{
	const FString Isles = TEXT("textures/gui/presets/isles.png"); struct FKnown { FString Of, Name; }; static TMap<FString, FKnown> All; if (!bImage) return Isles; FKnown& K = All.FindOrAdd(Id); if (!K.Name.IsEmpty() && K.Of.Equals(Encoded, ESearchCase::CaseSensitive)) return K.Name; K.Of = Encoded; K.Name = Isles;
	TArray<uint8> Png, Px; int32 W = 0, H = 0; if (!FBase64::Decode(Encoded, Png) || !MCDecodePngToBGRA(Png, W, H, Px)) { UE_LOG(LogMCUnreal, Warning, TEXT("REALMS: the picture of the template %s cannot be read"), *Id); return K.Name; } K.Name = TEXT("realms_dynamic_") + FMD5::HashAnsiString(*Id); MCGui_SetPicture(K.Name, W, H, TArray<FColor>((const FColor*)Px.GetData(), W * H)); return K.Name;
}
TSharedRef<FRlmImage> Rlm_Logo() { return MakeShared<FRlmImage>(128, 34, TEXT("textures/gui/title/realms.png"), false, 128, 64); }

FMCRichText Rlm_VersionText(const FString& Version, bool bCompatible) { return Rlm_VersionColor(Version, bCompatible ? -8355712 : -2142128); }
FMCRichText Rlm_VersionColor(const FString& Version, int32 Color) { return Version.TrimStartAndEnd().IsEmpty() ? FMCRichText() : Rlm_Color(Rlm_Lit(Version), Color); }
FMCRichText Rlm_GameModeText(int32 GameMode, bool bHardcore)
{
	static const TCHAR* const Keys[] = { TEXT("gameMode.survival"), TEXT("gameMode.creative"), TEXT("gameMode.adventure"), TEXT("gameMode.spectator") };
	return bHardcore ? Rlm_Color(Rlm_T(TEXT("gameMode.hardcore")), -65536) : Rlm_T(Keys[GameMode >= 0 && GameMode < 4 ? GameMode : 0]);
}

FString Rlm_ExtendUrl(const FString& Subscription, const FGuid& Player, bool bTrial)
{
	FString Url = TEXT("https://aka.ms/ExtendJavaRealms"); if (Subscription.IsEmpty()) return Url; Url += FString::Printf(TEXT("?subscriptionId=%s&profileId=%s"), *Subscription, *Player.ToString(EGuidFormats::Digits).ToLower()); if (bTrial) Url += TEXT("&ref=expiredTrial"); return Url;
}

TArray<FRlmTextLine> Rlm_Decompose(const FString& Text, const TArray<FRlmSegment>& Links) // each %link is the next of them
{
	TArray<FRlmTextLine> All; TArray<FString> Lines; Text.ParseIntoArray(Lines, TEXT("\n"), false); int32 Next = 0; for (const FString& Line : Lines) { FRlmTextLine& To = All.AddDefaulted_GetRef(); TArray<FString> Between; Line.ParseIntoArray(Between, TEXT("%link"), false); for (int32 I = 0; I < Between.Num(); ++I) { if (I && Links.IsValidIndex(Next)) To.Add(Links[Next]); Next += I > 0; if (!Between[I].IsEmpty()) To.Add({ Between[I], FString() }); } } while (All.Num() > 1 && !All.Last().Num()) All.Pop(); if (!All.Num()) All.AddDefaulted(); return All;
}
