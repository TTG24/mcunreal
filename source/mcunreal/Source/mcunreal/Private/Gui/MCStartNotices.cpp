// MCStartNotices.cpp, see MCStartNotices.h.
#include "Gui/MCStartNotices.h"
#include "Gui/MCConfirmScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCTooltip.h"     // MCLang
#include "Gui/MCWorldRepair.h" // MCRichArgs, MCGui_TitleBackground
#include "Net/MCAccount.h"
#include "Sound/MCSoundManager.h"
#include "MCUnreal.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "DynamicRHI.h"
#include "HAL/PlatformProcess.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Internationalization/Regex.h"
#include "Misc/CommandLine.h"
#include "RHIGlobals.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

static const TCHAR* const GMCSNHelp = TEXT("https://aka.ms/mcjavamoderation"); // CommonLinks.SUSPENSION_HELP

// ---------- the answers (UserApiService.fetchProperties, MinecraftSessionService.fetchProfile) ----------
static bool GMCSNServers = true, GMCSNRealms = true, GMCSNBanned = false, GMCSNNameBan = false, GMCSNSkinBan = false, GMCSNBegun = false, GMCSNShown = false; // without an answer: OFFLINE_PROPERTIES, everything allowed
static FMCBanDetails GMCSNBan; static FString GMCSNName; static int32 GMCSNWaiting = 0;

static void MCSN_Get(const FString& Url, bool bToken, TFunction<void(const TSharedPtr<FJsonObject>&)> Done)
{
	if (FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) && !Url.StartsWith(TEXT("http://127.0.0.1"))) return; // a test run asks the real services nothing (as Net/MCFriendsService.h)
	++GMCSNWaiting; const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Q = FHttpModule::Get().CreateRequest(); Q->SetURL(Url); Q->SetVerb(TEXT("GET")); Q->SetTimeout(10.0f); if (bToken) Q->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + MCAccount().AccessToken);
	Q->OnProcessRequestComplete().BindLambda([Done](FHttpRequestPtr, FHttpResponsePtr R, bool bOk)
	{
		const int32 Code = bOk && R ? R->GetResponseCode() : 0; TSharedPtr<FJsonObject> J; if (Code == 200) FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(R->GetContentAsString()), J);
		auto End = [Done, J, Code] { UE_LOG(LogMCUnreal, Log, TEXT("ACCOUNT: start answer %d"), Code); if (J) Done(J); --GMCSNWaiting; }; if (IsInGameThread()) End(); else AsyncTask(ENamedThreads::GameThread, End);
	});
	Q->ProcessRequest();
}

void MCStartNotices_Begin()
{
	if (GMCSNBegun) return; GMCSNBegun = true; const FMCAccount& A = MCAccount(); if (!A.IsValid()) return; GMCSNName = A.Name;
	MCSN_Get(MCAccount_ServicesHost() + TEXT("/player/attributes"), true, [](const TSharedPtr<FJsonObject>& J) // UserAttributesResponse
	{
		const TSharedPtr<FJsonObject>* P = nullptr; const TSharedPtr<FJsonObject>* O = nullptr;
		if (J->TryGetObjectField(TEXT("privileges"), P))
		{
			GMCSNServers = (*P)->TryGetObjectField(TEXT("multiplayerServer"), O) && (*O)->HasTypedField<EJson::Boolean>(TEXT("enabled")) && (*O)->GetBoolField(TEXT("enabled"));
			GMCSNRealms = (*P)->TryGetObjectField(TEXT("multiplayerRealms"), O) && (*O)->HasTypedField<EJson::Boolean>(TEXT("enabled")) && (*O)->GetBoolField(TEXT("enabled"));
		}
		if (!J->TryGetObjectField(TEXT("banStatus"), P) || !(*P)->TryGetObjectField(TEXT("bannedScopes"), O)) return;
		const TSharedPtr<FJsonObject>* S = nullptr; if (!(*O)->TryGetObjectField(TEXT("MULTIPLAYER"), S)) return; // BanDetails.MULTIPLAYER_SCOPE
		GMCSNBanned = true; GMCSNBan = FMCBanDetails(); (*S)->TryGetStringField(TEXT("reason"), GMCSNBan.Reason); GMCSNBan.bHasMessage = (*S)->TryGetStringField(TEXT("reasonMessage"), GMCSNBan.ReasonMessage);
		const TSharedPtr<FJsonValue> X = (*S)->TryGetField(TEXT("expires")); if (!X || X->IsNull()) return;
		if (X->Type == EJson::Number) { GMCSNBan.bTemporary = true; GMCSNBan.Expires = FDateTime::FromUnixTimestamp((int64)(X->AsNumber() / 1000.0)); } else GMCSNBan.bTemporary = FDateTime::ParseIso8601(*X->AsString(), GMCSNBan.Expires);
	});
	MCSN_Get(MCAccount_SessionHost() + TEXT("/session/minecraft/profile/") + A.Id.ToString(EGuidFormats::Digits).ToLower() + TEXT("?unsigned=false"), false, [](const TSharedPtr<FJsonObject>& J) // MinecraftProfilePropertiesResponse
	{
		J->TryGetStringField(TEXT("name"), GMCSNName); const TArray<TSharedPtr<FJsonValue>>* A = nullptr; if (!J->TryGetArrayField(TEXT("profileActions"), A)) return;
		for (const TSharedPtr<FJsonValue>& V : *A) { FString T; const TSharedPtr<FJsonObject>* O = nullptr; if (V && V->TryGetObject(O)) (*O)->TryGetStringField(TEXT("updateType"), T); else if (V) V->TryGetString(T); GMCSNNameBan |= T == TEXT("FORCED_NAME_CHANGE"); GMCSNSkinBan |= T == TEXT("USING_BANNED_SKIN"); }
	});
}
bool MCStartNotices_Pending() { return GMCSNWaiting > 0; }

FString MCStartNotices_MultiplayerDisabledKey()
{
	if (GMCSNServers && !GMCSNBanned && !GMCSNNameBan) return FString(); // Minecraft.allowsMultiplayer
	if (GMCSNNameBan) return TEXT("title.multiplayer.disabled.banned.name");
	return GMCSNBanned ? (GMCSNBan.bTemporary ? TEXT("title.multiplayer.disabled.banned.temporary") : TEXT("title.multiplayer.disabled.banned.permanent")) : TEXT("title.multiplayer.disabled");
}
bool MCStartNotices_AllowsRealms() { return GMCSNRealms && !GMCSNBanned; }

// ---------- BanNoticeScreens ----------
static TArray<int32> GMCSNQueue; // 0 account, 1 name, 2 skin (addInitialScreens order)
static FMCConfirmLinkScreen GMCSNLink; static int32 GMCSNAnswer = INDEX_NONE;
static int32 GMCSNW = 427, GMCSNH = 240;

static FMCTextRun MCSN_Bold() { FMCTextRun R; R.bBold = true; return R; }
static FMCRichText MCSN_Reason(const FMCBanDetails& B) // getBanReasonText, BanReason.byId
{
	bool bNumeric = !B.Reason.IsEmpty(); for (const TCHAR C : B.Reason) bNumeric &= FChar::IsDigit(C); if (!bNumeric) return MCRichArgs(TEXT("gui.banned.description.unknownreason"), {});
	const int32 Id = FCString::Atoi(*B.Reason); const TCHAR* Name = nullptr;
	switch (Id)
	{
	case 2: Name = TEXT("false_reporting"); break; case 5: Name = TEXT("hate_speech"); break; case 16: case 25: Name = TEXT("hate_terrorism_notorious_figure"); break;
	case 17: case 19: case 23: case 31: Name = TEXT("generic_violation"); break; case 21: Name = TEXT("harassment_or_bullying"); break; case 27: Name = TEXT("defamation_impersonation_false_information"); break;
	case 28: Name = TEXT("drugs"); break; case 29: Name = TEXT("fraud"); break; case 30: Name = TEXT("spam_or_advertising"); break; case 32: Name = TEXT("nudity_or_pornography"); break;
	case 33: case 35: case 36: Name = TEXT("sexually_inappropriate"); break; case 34: Name = TEXT("extreme_violence_or_gore"); break; case 53: Name = TEXT("imminent_harm_to_person_or_property"); break; default: break;
	}
	const FMCRichText Num = MCPlainText(FString::FromInt(Id));
	const FMCRichText What = Name ? MCRichArgs(*(FString(TEXT("gui.banned.reason.")) + Name), {}, MCSN_Bold()) : B.bHasMessage ? MCRichArgs(TEXT("gui.banned.description.reason_id_message"), { Num, MCPlainText(B.ReasonMessage) }, MCSN_Bold()) : MCRichArgs(TEXT("gui.banned.description.reason_id"), { Num }, MCSN_Bold());
	return MCRichArgs(TEXT("gui.banned.description.reason"), { What });
}
static FMCRichText MCSN_Status(const FMCBanDetails& B) // getBanStatusText, getBanDurationText
{
	if (!B.bTemporary) return MCRichArgs(TEXT("gui.banned.description.permanent"), {}, MCSN_Bold());
	const int64 Seconds = (int64)(B.Expires - FDateTime::UtcNow()).GetTotalSeconds(), Hours = Seconds / 3600; const FMCRichText Time = Hours > 72 ? MCRichArgs(TEXT("gui.days"), { MCPlainText(LexToString(Seconds / 86400)) }) : Hours < 1 ? MCRichArgs(TEXT("gui.minutes"), { MCPlainText(LexToString(Seconds / 60)) }) : MCRichArgs(TEXT("gui.hours"), { MCPlainText(LexToString(Hours)) });
	return MCRichArgs(TEXT("gui.banned.description.temporary"), { MCRichArgs(TEXT("gui.banned.description.temporary.duration"), { Time }, MCSN_Bold()) });
}
static void MCSN_OpenNext()
{
	if (!GMCSNQueue.Num()) return; const int32 Kind = GMCSNQueue[0]; FMCConfirmLinkScreen& C = GMCSNLink; C.Open(GMCSNW, GMCSNH, GMCSNHelp, true); C.bKeyboardNav = false; GMCSNAnswer = INDEX_NONE; const FMCRichText Link = MCPlainText(GMCSNHelp);
	if (Kind == 0) { C.Title = MCRichArgs(GMCSNBan.bTemporary ? TEXT("gui.banned.title.temporary") : TEXT("gui.banned.title.permanent"), {}, MCSN_Bold()); C.Message = MCRichArgs(TEXT("gui.banned.description"), { MCSN_Reason(GMCSNBan), MCSN_Status(GMCSNBan), Link }); }
	else if (Kind == 1) { FMCRichText N = MCPlainText(GMCSNName); for (FMCTextRun& R : N) { R.bHasColor = true; R.Color = 0xFFFF55; } C.Title = MCRichArgs(TEXT("gui.banned.name.title"), {}, MCSN_Bold()); C.Message = MCRichArgs(TEXT("gui.banned.name.description"), { N, Link }); }
	else { C.Title = MCRichArgs(TEXT("gui.banned.skin.title"), {}, MCSN_Bold()); C.Message = MCRichArgs(TEXT("gui.banned.skin.description"), { Link }); }
	C.NoText = C.NoButton.Text = MCPlainText(MCLang(TEXT("gui.acknowledge"))); C.OnOpen = [] { GMCSNAnswer = 1; }; C.OnCopy = C.OnNo = [] { GMCSNAnswer = 0; };
}

// ---------- UnsupportedGraphicsWarningScreen ----------
static bool GMCSNGpuShow = false, GMCSNGpuDismissed = false, GMCSNGpuOpen = false; static TFunction<void(bool)> GMCSNGpuDone; static FMCFocusNav GMCSNGpuNav; static bool GMCSNGpuKeyboard = false;
static const TArray<TPair<FString, FString>>& MCSN_GpuWarnings() // Preparations.apply: renderer, version, vendor
{
	static TArray<TPair<FString, FString>> W; static bool bRead = false; if (bRead) return W; bRead = true;
	if (!GDynamicRHI || FCString::Strcmp(GDynamicRHI->GetName(), TEXT("OpenGL")) != 0) return W; // deviceInfo.backendName()
	auto Match = [](const TCHAR* Kind, const TArray<FString>& Patterns, const FString& Input) { FString All; for (const FString& P : Patterns) { FRegexMatcher M(FRegexPattern(P, ERegexPatternFlags::CaseInsensitive), Input); while (M.FindNext()) All += (All.IsEmpty() ? TEXT("") : TEXT(", ")) + M.GetCaptureGroup(0); } if (!All.IsEmpty()) W.Emplace(Kind, All); };
	Match(TEXT("version"), { TEXT("\\bMetal\\b") }, GRHIAdapterUserDriverVersion); // the only entry of assets/minecraft/gpu_warnlist.json in 26.4
	return W;
}
bool MCGpuWarnlist_WillShow() { return MCSN_GpuWarnings().Num() && !GMCSNGpuDismissed; }
void MCGpuWarnlist_Show() { GMCSNGpuShow = true; }
bool MCGpuWarnlist_IsShowing() { return GMCSNGpuShow && !GMCSNGpuDismissed; }
void MCGpuWarnlist_Reset() { GMCSNGpuShow = GMCSNGpuDismissed = false; }
void MCGpuWarnlist_OpenScreen(TFunction<void(bool)> Accepted) { GMCSNGpuDone = MoveTemp(Accepted); GMCSNGpuOpen = true; GMCSNGpuNav.Focused = -1; GMCSNGpuKeyboard = false; }

struct FMCSNGpuPos { TArray<FMCRichText> Lines; int32 Top = 0; FMCButton Accept, Cancel; };
static FMCSNGpuPos MCSN_GpuPos()
{
	FMCSNGpuPos P; FMCRichText Name = MCPlainText(MCLang(TEXT("options.improvedTransparency"))); for (FMCTextRun& R : Name) R.bItalic = true;
	FMCRichText Text = MCRichArgs(TEXT("options.graphics.warning.message"), { Name, Name }); FMCTextRun Gray; Gray.bHasColor = true; Gray.Color = 0xAAAAAA; bool bFirst = true;
	for (const TCHAR* Kind : { TEXT("renderer"), TEXT("vendor"), TEXT("version") }) for (const TPair<FString, FString>& W : MCSN_GpuWarnings()) if (W.Key == Kind) { Text.Append(MCPlainText(bFirst ? TEXT("\n\n") : TEXT("\n"))); bFirst = false; Text.Append(MCRichArgs(*(FString(TEXT("options.graphics.warning.")) + Kind), { MCPlainText(W.Value) }, Gray)); }
	P.Accept.Text = MCPlainText(MCLang(TEXT("options.graphics.warning.accept"))); P.Cancel.Text = MCPlainText(MCLang(TEXT("options.graphics.warning.cancel")));
	const int32 BW = 40 + FMath::Max(MCGui_Width(P.Accept.Text), MCGui_Width(P.Cancel.Text)), Advance = BW + 10, Content = Advance * 2; MCGui_Split(Text, Content, P.Lines); const int32 H = P.Lines.Num() * 9; P.Top = (int32)(GMCSNH / 2.0 - H / 2.0);
	int32 X = (int32)(GMCSNW / 2.0 - Content / 2.0), Id = 0; for (FMCButton* B : { &P.Accept, &P.Cancel }) { B->X = X; B->Y = P.Top + H + 18; B->W = BW; B->H = 20; B->bKeyboard = GMCSNGpuKeyboard; B->bFocused = GMCSNGpuKeyboard && GMCSNGpuNav.Focused == Id++; X += Advance; }
	return P;
}
static void MCSN_GpuAnswer(bool bYes) { GMCSNGpuDismissed = true; GMCSNGpuOpen = false; const TFunction<void(bool)> F = MoveTemp(GMCSNGpuDone); GMCSNGpuDone = nullptr; if (F) F(bYes); }

// ---------- as one screen of the menu ----------
void MCStartNotices_Tick()
{
	if (GMCSNShown || !GMCSNBegun || MCStartNotices_Pending()) return; GMCSNShown = true;
	if (GMCSNBanned) GMCSNQueue.Add(0); if (GMCSNNameBan) GMCSNQueue.Add(1); if (GMCSNSkinBan) GMCSNQueue.Add(2);
	MCSN_OpenNext();
}
bool MCStartNotices_IsOpen() { return GMCSNGpuOpen || GMCSNQueue.Num() > 0; }
void MCStartNotices_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	GMCSNW = GuiW; GMCSNH = GuiH; const int32 From = L.Ops.Num();
	if (GMCSNGpuOpen)
	{
		const FMCSNGpuPos P = MCSN_GpuPos(); L.MenuBackground(GuiW, GuiH, false); FMCRichText T = MCPlainText(MCLang(TEXT("options.graphics.warning.title"))); for (FMCTextRun& R : T) { R.bHasColor = true; R.Color = 0xFF5555; }
		L.Centered(T, GuiW / 2, P.Top - 18, -1); int32 Y = P.Top; for (const FMCRichText& R : P.Lines) { L.Centered(R, GuiW / 2, Y, -1); Y += 9; } P.Accept.Draw(L, Mx, My, NowMs); P.Cancel.Draw(L, Mx, My, NowMs); return;
	}
	if (!GMCSNQueue.Num()) return; GMCSNLink.GuiW = GuiW; GMCSNLink.GuiH = GuiH; GMCSNLink.Draw(L, Mx, My, NowMs); MCGui_TitleBackground(L, From);
}
static void MCSN_Dispatch()
{
	if (GMCSNAnswer == INDEX_NONE) return; const bool bOpen = GMCSNAnswer == 1; GMCSNAnswer = INDEX_NONE; if (bOpen) FPlatformProcess::LaunchURL(GMCSNHelp, nullptr, nullptr); // Blaze3D.openUri, then the next screen either way
	if (GMCSNQueue.Num()) GMCSNQueue.RemoveAt(0); MCSN_OpenNext();
}
bool MCStartNotices_Click(int32 Mx, int32 My)
{
	if (GMCSNGpuOpen) { const FMCSNGpuPos P = MCSN_GpuPos(); GMCSNGpuKeyboard = false; const bool bYes = P.Accept.Hit(Mx, My); if (bYes || P.Cancel.Hit(Mx, My)) { MCUi_Click(); MCSN_GpuAnswer(bYes); } return true; }
	if (!GMCSNQueue.Num()) return false; if (GMCSNLink.Click(Mx, My)) MCUi_Click(); MCSN_Dispatch(); return true;
}
void MCStartNotices_Key(int32 Vk, bool bShift)
{
	const bool bSelect = Vk == 40 || Vk == 44 || Vk == 88;
	if (GMCSNGpuOpen)
	{
		const FMCSNGpuPos P = MCSN_GpuPos(); GMCSNGpuKeyboard = true; GMCSNGpuNav.ScreenW = GMCSNW; GMCSNGpuNav.ScreenH = GMCSNH; GMCSNGpuNav.Items.Reset(); GMCSNGpuNav.Items.Add({ P.Accept.X, P.Accept.Y, P.Accept.W, 20, true, 1 }); GMCSNGpuNav.Items.Add({ P.Cancel.X, P.Cancel.Y, P.Cancel.W, 20, true, 0 });
		if (Vk == 9) GMCSNGpuNav.Tab(!bShift); else if (Vk >= 1073741903 && Vk <= 1073741906) GMCSNGpuNav.Arrow(3 - (Vk - 1073741903)); else if (bSelect) { const int32 I = GMCSNGpuNav.PressSelection(); if (I >= 0) { MCSoundManager::PlayUi(); MCSN_GpuAnswer(I == 0); } }
		return; // shouldCloseOnEsc false
	}
	if (!GMCSNQueue.Num()) return; if (GMCSNLink.Key(Vk, bShift) && bSelect) MCSoundManager::PlayUi(); MCSN_Dispatch();
}

#if !UE_BUILD_SHIPPING
// mc.test.bannotice <temporary|permanent|name|skin|gpu>: the screens with made up answers, no request.
static FAutoConsoleCommand GMCTestBanNotice(TEXT("mc.test.bannotice"), TEXT("mc.test.bannotice <temporary|permanent|name|skin|gpu> [reason id] - show a start notice."), FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
{
	const FString P = Args.Num() ? Args[0] : FString(); GMCSNQueue.Reset(); GMCSNBan = FMCBanDetails(); GMCSNBan.Reason = Args.Num() > 1 ? Args[1] : FString(TEXT("5")); GMCSNBan.bTemporary = P == TEXT("temporary"); GMCSNBan.Expires = FDateTime::UtcNow() + FTimespan(100, 0, 0); if (GMCSNName.IsEmpty()) GMCSNName = TEXT("Player");
	if (P == TEXT("gpu")) { MCGpuWarnlist_OpenScreen([](bool b) { UE_LOG(LogMCUnreal, Log, TEXT("GPU warning answered %d"), b ? 1 : 0); }); return; }
	GMCSNQueue.Add(P == TEXT("name") ? 1 : P == TEXT("skin") ? 2 : 0); MCSN_OpenNext(); UE_LOG(LogMCUnreal, Log, TEXT("mc.test.bannotice %s"), *P);
}));
#endif
