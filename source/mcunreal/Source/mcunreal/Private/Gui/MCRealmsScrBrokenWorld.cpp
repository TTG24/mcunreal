// When a world no longer works: its slots can be tried or downloaded one by one.
#include "Gui/MCRealmsPage.h"

namespace RlmBroken
{
constexpr int32 RowH = 13, Row0 = 40, Step = 110, Frame = 80;
struct FScreen final : FRlmScreen
{
	FRlmScreenPtr Back; FMCRealmsServerRef Server; int64 Id; TSet<int32> Got; int32 Ticks = 0; // Got: slots that were downloaded
	FScreen(FRlmScreenPtr B, int64 I, bool bMinigame) : FRlmScreen(Rlm_T(bMinigame ? TEXT("mco.brokenworld.minigame.title") : TEXT("mco.brokenworld.title"))), Back(B), Id(I) {} static FMCRichText Line(int32 I) { return Rlm_T(I ? TEXT("mco.brokenworld.message.line2") : TEXT("mco.brokenworld.message.line1")); }
	TSharedRef<FScreen> Me() { return StaticCastSharedRef<FScreen>(AsShared()); } int32 SlotX(int32 Slot) const { return W / 2 - 150 + (Slot - 1) * Step; } void Tick() override { ++Ticks; } void OnClose() override { Rlm_SetScreen(Back); } FString Narration() override { return MCTextString(Title) + TEXT(" ") + MCTextString(Line(0)) + TEXT(" ") + MCTextString(Line(1)); }
	static void Trouble(const FMCRealmsFail& F, const FRlmScreenPtr& Then) { UE_LOG(LogMCUnreal, Error, TEXT("Realms: could not get the world")); Rlm_SetScreen(RlmScr_Error(F, Then)); }
	void Init() override
	{
		Add(MakeShared<FRlmButton>(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }, 150, 20, (W - 150) / 2, Row0 + 13 * RowH - 5)); if (Server) { Slots(); return; } Ask<FMCRealmsServerRef>([R = Id](FMCRealmsClient& C, FMCRealmsFail& F) { return C.GetOwnRealm(R, F); }, [this](FMCRealmsServerRef& V, FMCRealmsFail& F) { if (F) { Trouble(F, Back); return; } Server = V; Slots(); });
	}
	void Slots()
	{
		for (const auto& S : Server->Slots) { const int32 I = S.Key; const bool bPlay = I != Server->ActiveSlot || Server->IsMinigame(); TSharedRef<FRlmButton> B = Add(MakeShared<FRlmButton>(Rlm_T(bPlay ? TEXT("mco.brokenworld.play") : TEXT("mco.brokenworld.download")), [this, I, bPlay] { if (bPlay) Rlm_SetScreen(RlmScr_LongTask(Back, { RlmTask_SwitchSlot(Server->Id, I, [M = Me()] { M->Play(); }) })); else Rlm_SetScreen(RlmPopup_Info(Self(), Rlm_T(TEXT("mco.configure.world.restore.download.question.line1")), [M = Me(), I](FRlmPopup&) { M->Download(I); })); }, 80, 20, SlotX(I), Row0 + 8 * RowH)); B->bActive = !bPlay || !S.Value.Options.bEmpty; if (Got.Contains(I)) { B->bActive = false; B->SetMsg(Rlm_T(TEXT("mco.brokenworld.downloaded"))); } }
	}
	void Play() { if (Server->State == EMCRealmsState::Closed) { Rlm_SetScreen(RlmScr_LongTask(Self(), { RlmTask_Open(Server, Self(), true) })); return; } MCRealms_Call<FMCRealmsServerRef>([R = Id](FMCRealmsClient& C, FMCRealmsFail& F) { return C.GetOwnRealm(R, F); }, [M = Me()](FMCRealmsServerRef& V, FMCRealmsFail& F) { if (F) Trouble(F, M->Back); else RlmMain_Play(V, M); }); }
	void Download(int32 I) { MCRealms_Call<FMCRealmsDownloadInfo>([R = Server->Id, I](FMCRealmsClient& C, FMCRealmsFail& F) { return C.RequestDownloadInfo(R, I, F); }, [M = Me(), I](FMCRealmsDownloadInfo& V, FMCRealmsFail& F) { if (F) { Trouble(F, M); return; } Rlm_SetScreen(RlmScr_Download(M, V, M->Server->WorldName(I), [M, I](bool bOk) { if (bOk) { M->Got.Add(I); M->Rebuild(); } else Rlm_SetScreen(M); })); }); }
	void Render(FRlmG& G) override
	{
		FRlmScreen::Render(G); G.L.Centered(Title, W / 2, 17, -1); for (int32 I = 0; I < 2; ++I) G.L.Centered(Line(I), W / 2, Row0 - RowH + 3 + I * 12, RlmInk::Grey); if (!Server) return;
		for (const auto& S : Server->Slots)
		{
			const FMCRealmsOptions& O = S.Value.Options; const int32 I = S.Key, Px = SlotX(I), Py = Row0 + RowH + 5; const bool bOn = Server->ActiveSlot == I && !Server->IsMinigame(); static const TCHAR* const Views[] = { TEXT("textures/gui/title/background/panorama_0.png"), TEXT("textures/gui/title/background/panorama_2.png"), TEXT("textures/gui/title/background/panorama_3.png") };
			const FString Picture = O.bEmpty ? FString(TEXT("textures/gui/realms/empty_frame.png")) : O.bTemplateImage && O.TemplateId != -1 ? Rlm_TemplateTexture(LexToString(O.TemplateId), O.TemplateImage, true) : I >= 1 && I <= 3 ? FString(Views[I - 1]) : Rlm_TemplateTexture(LexToString(Server->MinigameId), Server->MinigameImage, Server->bMinigameImage);
			const int32 Shine = (int32)((0.9 + 0.1 * FMath::Cos(Ticks * 0.2)) * 255), Tint = bOn ? (int32)(0xFF000000 | Shine * 0x10101) : (int32)0xFF8E8E8E; G.L.Texture(Picture, Px + 3, Py + 3, 0, 0, 74, 74, 74, 74, Tint); G.L.Sprite(TEXT("widget/slot_frame"), Px, Py, Frame, Frame, bOn ? -1 : Tint); G.L.Centered(Rlm_Lit(O.GetSlotName(I)), Px + Frame / 2, Py + 66, -1); // the one in use glows
		}
	}
};
}
FRlmScreenPtr RlmScr_BrokenWorld(FRlmScreenPtr Last, int64 ServerId, bool bMinigame) { return MakeShared<RlmBroken::FScreen>(MoveTemp(Last), ServerId, bMinigame); }
