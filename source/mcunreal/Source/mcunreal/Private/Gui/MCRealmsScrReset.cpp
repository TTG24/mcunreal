// Where a new world for a Realm comes from: made anew, uploaded, or one of the ready ones.
#include "Gui/MCRealmsPage.h"

namespace RlmReset
{
struct FKind { const TCHAR* Key; const TCHAR* Picture; int32 Type; }; constexpr int32 Make = -1, Upload = -2; // Type: of the ready worlds
const FKind Kinds[] = { { TEXT("mco.reset.world.generate"), TEXT("new_world"), Make }, { TEXT("mco.upload.select.world.title"), TEXT("upload"), Upload }, { TEXT("mco.reset.world.template"), TEXT("survival_spawn"), (int32)EMCRealmsWorldType::Normal }, { TEXT("mco.reset.world.adventure"), TEXT("adventure"), (int32)EMCRealmsWorldType::AdventureMap }, { TEXT("mco.reset.world.experience"), TEXT("experience"), (int32)EMCRealmsWorldType::Experience }, { TEXT("mco.reset.world.inspiration"), TEXT("inspiration"), (int32)EMCRealmsWorldType::Inspiration } };
struct FPicture final : FRlmButton { FString Of; FPicture(const FMCRichText& T, TFunction<void()> P, const FString& I) : FRlmButton(T, MoveTemp(P), 60, 69), Of(I) {} void Contents(FRlmG& G) override { const bool b = Highlighted(); const int32 Tint = b ? 0xFF8E8E8E : 0xFFFFFFFF; G.L.Texture(Of, X + 2, Y + 2, 0, 0, 56, 56, 56, 56, Tint); G.L.Sprite(TEXT("widget/slot_frame"), X, Y, 60, 60, Tint); G.L.Centered(Msg, X + 28, Y - 14, b ? RlmInk::Grey : -1); } };
struct FScreen final : FRlmPage
{
	using FLists = TMap<int32, FMCRealmsTemplateList>; FMCRealmsServerRef Server; int32 Slot; FMCRichText Under, Doing; FRlmTaskRef First; TFunction<void()> Then; TSharedRef<FLists> Ready_ = MakeShared<FLists>(); // Doing: what the task is called; First: makes the Realm itself; Ready_: the first page of each kind, read beforehand
	FScreen(FRlmScreenPtr B, FMCRealmsServerRef S, int32 I, const TCHAR* T, const TCHAR* U, int32 Ink, const TCHAR* D, FRlmTaskRef F, TFunction<void()> N) : FRlmPage(Rlm_T(T), B), Server(S), Slot(I), Under(Rlm_Color(Rlm_T(U), Ink)), Doing(Rlm_T(D)), First(F), Then(MoveTemp(N)) {}
	FString Narration() override { return MCTextString(Title) + TEXT(". ") + MCTextString(Under); } void Head() override { TSharedRef<FRlmLinear> C = Rlm_Column(); C->Default.Pad(3).Center(); Layout.Header->Add(C); C->Add(MakeShared<FRlmString>(Title)); C->Add(MakeShared<FRlmString>(Under)); }
	void Build() override { TSharedRef<FRlmGrid> G = MakeShared<FRlmGrid>(); G->Default.PadX(16); Layout.Contents->Add(G); FRlmRows R(G, 3); int32 N = 0; for (const FKind& K : Kinds) { if (N++ == 3) R.Add(MakeShared<FRlmSpacer>(0, 16), 3); R.Add(MakeShared<FPicture>(Rlm_T(K.Key), [this, &K] { Pick(K); }, FString::Printf(TEXT("textures/gui/realms/%s.png"), K.Picture))); } Layout.Footer->Add(BackButton()); }
	void Ready() override
	{
		if (Ready_->Num()) return; MCRealms_Call<FLists>([](FMCRealmsClient& C, FMCRealmsFail& F) { FLists R; for (const FKind& K : Kinds) if (K.Type >= 0 && !F) R.Add(K.Type, C.FetchTemplates(1, 10, (EMCRealmsWorldType)K.Type, F)); return R; }, [To = Ready_](FLists& V, FMCRealmsFail& F) { if (!Failed_(F)) *To = MoveTemp(V); });
	}
	static bool Failed_(const FMCRealmsFail& F) { if (F) UE_LOG(LogMCUnreal, Error, TEXT("Realms: could not get the ready worlds")); return (bool)F; }
	void Pick(const FKind& K)
	{
		if (K.Type == Make) { Rlm_CreateWorld(Back, Self(), Slot, Server, First); return; } if (K.Type == Upload) { Rlm_SetScreen(RlmScr_SelectUpload(First, Server->Id, Slot, Self(), Slot)); return; }
		Rlm_SetScreen(RlmScr_SelectTemplate(Rlm_T(K.Key), [this, Keep = Self()](const FMCRealmsTemplate* T) { Rlm_SetScreen(Keep); if (T) { TArray<FRlmTaskRef> Do; if (First) Do.Add(First); if (Slot != Server->ActiveSlot) Do.Add(RlmTask_SwitchSlot(Server->Id, Slot, [] {})); Do.Add(RlmTask_ResetTemplate(*T, Server->Id, Doing, Then)); Rlm_SetScreen(RlmScr_LongTask(Back, Do)); } RlmMain_RefreshServerList(); }, (EMCRealmsWorldType)K.Type, Ready_->Find(K.Type)));
	}
};
}
FRlmScreenPtr RlmScr_ResetForNewRealm(FRlmScreenPtr Last, FMCRealmsServerRef S, FRlmTaskRef Creation, TFunction<void()> Reset) { return MakeShared<RlmReset::FScreen>(Last, S, S->ActiveSlot, TEXT("mco.selectServer.create"), TEXT("mco.selectServer.create.subtitle"), RlmInk::Grey, TEXT("mco.create.world.reset.title"), Creation, MoveTemp(Reset)); }
FRlmScreenPtr RlmScr_ResetForEmptySlot(FRlmScreenPtr Last, int32 Slot, FMCRealmsServerRef S, TFunction<void()> Reset) { return MakeShared<RlmReset::FScreen>(Last, S, Slot, TEXT("mco.configure.world.switch.slot"), TEXT("mco.configure.world.switch.slot.subtitle"), RlmInk::Grey, TEXT("mco.create.world.reset.title"), FRlmTaskRef(), MoveTemp(Reset)); }
FRlmScreenPtr RlmScr_ResetForSlot(FRlmScreenPtr Last, FMCRealmsServerRef S, TFunction<void()> Reset) { return MakeShared<RlmReset::FScreen>(Last, S, S->ActiveSlot, TEXT("mco.reset.world.title"), TEXT("mco.reset.world.warning"), RlmInk::Red, TEXT("mco.reset.world.resetting.screen.title"), FRlmTaskRef(), MoveTemp(Reset)); }
