// The copies that Realms keeps of a world, and what changed from one to the next.
#include "Gui/MCGuiDraw.h"
#include "Gui/MCRealmsPage.h"

namespace RlmBackup
{
FMCRichText KeyText(const FString& Key) // "game_mode" is said as "gameMode"
{
	static const TCHAR* const Known[] = { TEXT("template_name"), TEXT("game_difficulty"), TEXT("name"), TEXT("game_server_version"), TEXT("uploaded"), TEXT("enabled_packs"), TEXT("description"), TEXT("game_mode"), TEXT("seed"), TEXT("world_type") }; FString Name = TEXT("undefined"); for (const TCHAR* K : Known) if (Key.Equals(K)) { Name.Reset(); bool bUp = false; for (const TCHAR C : Key) { if (C == '_') { bUp = true; continue; } Name.AppendChar(bUp ? FChar::ToUpper(C) : C); bUp = false; } } if (Name == TEXT("enabledPacks")) Name = TEXT("enabledPack"); return Rlm_T(*(TEXT("mco.backup.entry.") + Name));
}
FMCRichText ValueText(const FString& Key, const FString& V)
{
	auto OfList = [&V](const TCHAR* Before, std::initializer_list<const TCHAR*> Names) { int32 I; return LexTryParseString(I, *V) && I >= 0 && I < (int32)Names.size() ? Rlm_T(*(FString(Before) + Names.begin()[I])) : Rlm_T(TEXT("mco.backup.unknown")); }; const bool bGame = Key.Contains(TEXT("game")); if (bGame && Key.Contains(TEXT("mode"))) return OfList(TEXT("selectWorld.gameMode."), { TEXT("survival"), TEXT("creative"), TEXT("adventure") }); if (bGame && Key.Contains(TEXT("difficulty"))) return OfList(TEXT("options.difficulty."), { TEXT("peaceful"), TEXT("easy"), TEXT("normal"), TEXT("hard") });
	if (Key != TEXT("world_type")) return Rlm_Lit(V); int32 Type = (int32)EMCRealmsWorldType::Unknown; for (int32 I = 0; I < Type; ++I) if (V.Equals(MCRealms_Name((EMCRealmsWorldType)I), ESearchCase::IgnoreCase)) Type = I; return Rlm_Lit(MCRealms_WorldTypeText((EMCRealmsWorldType)Type));
}
struct FChange final : FRlmEntry { FString Key, Value; FMCRichText Name, Is; FChange(const FString& K, const FString& V) : Key(K), Value(V), Name(KeyText(K)), Is(ValueText(K, V)) {} void Draw(FRlmG& G, bool) override { G.L.String(Name, CX(), CY(), RlmInk::Grey); G.L.String(Is, CX(), CY() + 12, -1); } FString Narration() override { return MCNarrate_Text(TEXT("narrator.select"), { Key + TEXT(" ") + Value }); } };
struct FInfo final : FRlmPage { FMCRealmsBackup Of; FInfo(FRlmScreenPtr B, const FMCRealmsBackup& O) : FRlmPage(Rlm_T(TEXT("mco.backup.info.title")), B), Of(O) {} void Build() override { Use(MakeShared<FRlmList>(true, W, Layout.ContentH(), Layout.HeaderH, 36)); for (const auto& C : Of.Changes) Rows->AddEntry(MakeShared<FChange>(C.Key, C.Value)); Layout.Footer->Add(BackButton()); } };

struct FList final : FRlmList { FList(int32 InW, const FRlmFrameLayout& F) : FRlmList(false, InW, F.ContentH(), F.HeaderH, 36) {} int32 RowW() const override { return 300; } };
struct FBackups final : FRlmPage
{
	FRlmConfigureRef Configure; FMCRealmsServerRef Server; int32 Slot; TArray<FMCRealmsBackup> All; bool bNone = false; TSharedPtr<FRlmButton> Download;
	struct FRow final : FRlmEntry
	{
		const FMCRealmsBackup Of; TArray<TSharedPtr<FRlmButton>> Buttons; // from the right
		FRow(FBackups& S, const FMCRealmsBackup& B) : Of(B)
		{
			bContainer = true; const int32 Wide = 8 + MCGui_Width(Rlm_T(TEXT("mco.backup.changes.tooltip"))); auto Button = [&](const TCHAR* Key, TFunction<void()> Do) { const FMCRichText T = Rlm_T(Key); Buttons.Add_GetRef(MakeShared<FRlmButton>(T, MoveTemp(Do), Wide))->Narration = MCNarrate_Text(TEXT("mco.backup.narration"), { When() }) + TEXT(". ") + MCNarrate_Text(TEXT("gui.narrate.button"), { MCTextString(T) }); };
			if (!S.Server->bExpired) Button(TEXT("mco.backup.button.restore"), [this, &S] { Rlm_SetScreen(RlmPopup_Warning(S.Self(), Rlm_T(TEXT("mco.configure.world.restore.question.line1"), { When(), MCTextString(Rlm_AgeFrom(Of.LastModifiedMs)) }), [this, &S, Keep = AsShared()](FRlmPopup&) { const FRlmConfigureRef To = S.Configure->NewScreen(); Rlm_SetScreen(RlmScr_LongTask(To, { RlmTask_Restore(Of, S.Server->Id, To) })); })); }); if (B.Changes.Num()) Button(TEXT("mco.backup.changes.tooltip"), [this, &S] { Rlm_SetScreen(RlmScr_BackupInfo(S.Self(), Of)); });
		}
		FString When() const { return Rlm_LocalDate(Of.LastModifiedMs, true); } TArray<FRlmPtr> Kids() override { TArray<FRlmPtr> R; for (int32 I = Buttons.Num(); I--;) R.Add(Buttons[I]); return R; }
		void Draw(FRlmG& G, bool) override { G.L.String(Rlm_T(TEXT("mco.backup.entry"), { MCTextString(Rlm_AgeFrom(Of.LastModifiedMs)) }), CX(), CYMid() - 11, Of.bUploaded ? 0xFF7FFF7F : 0xFFFFFFFF); G.L.String(Rlm_Lit(When()), CX(), CYMid() + 2, RlmInk::Dim); int32 At = CRight(); for (const auto& B : Buttons) { At -= B->GetW() + 8; B->SetPos(At, CYMid() - 10); B->Render(G); } }
	};
	FBackups(FRlmConfigureRef C, FMCRealmsServerRef S, int32 InSlot) : FRlmPage(Rlm_T(TEXT("mco.configure.world.backup")), C), Configure(C), Server(S), Slot(InSlot) {}
	void Build() override { Use(MakeShared<FList>(W, Layout)); TSharedRef<FRlmLinear> F = Foot(); Download = F->Add(Rlm_Button(Rlm_T(TEXT("mco.backup.button.download")), [this] { Rlm_SetScreen(RlmPopup_Info(Self(), Rlm_T(TEXT("mco.configure.world.restore.download.question.line1")), [this, Keep = Self()](FRlmPopup&) { Get(); })); })); Download->bActive = false; F->Add(BackButton()); }
	void Get() { const int32 On = Server->ActiveSlot; Rlm_SetScreen(RlmScr_LongTask(Configure->NewScreen(), { RlmTask_Download(Server->Id, Slot, FString::Printf(TEXT("%s (%s)"), Server->bName ? *Server->Name : TEXT(""), *Server->Slot(On).Options.GetSlotName(On)), Self()) })); }
	void Ready() override
	{
		Ask<TArray<FMCRealmsBackup>>([Id = Server->Id](FMCRealmsClient& C, FMCRealmsFail& F) { return C.BackupsFor(Id, F); }, [this](TArray<FMCRealmsBackup>& V, FMCRealmsFail& F)
		{
			if (Failed(F, TEXT("get the backups"), nullptr)) return; All = MoveTemp(V); bNone = !All.Num(); Download->bActive = !bNone; Rows->ClearEntries(); for (int32 I = 0; I < All.Num(); ++I)
			{
				FMCRealmsBackup& B = All[I]; if (I + 1 < All.Num()) for (const auto& M : B.Metadata) { const bool bWhen = M.Key.Contains(TEXT("uploaded")); const FString* Was = bWhen ? nullptr : All[I + 1].Meta(M.Key); if (Was && Was->Equals(M.Value)) continue; FMCRealmsBackup::Put(B.Changes, M.Key, bWhen ? Rlm_LocalDate(B.LastModifiedMs, true) : M.Value); B.bUploaded |= bWhen; } Rows->AddEntry(MakeShared<FRow>(*this, B)); // against the one before it
			}
		});
	}
	void Render(FRlmG& G) override { FRlmPage::Render(G); if (bNone) G.L.Centered(Rlm_T(TEXT("mco.backup.nobackups")), W / 2, Rows->GetY() + Rows->GetH() / 2 - 4, -1); }
};
}
FRlmScreenPtr RlmScr_BackupInfo(FRlmScreenPtr Last, const FMCRealmsBackup& Backup) { return MakeShared<RlmBackup::FInfo>(MoveTemp(Last), Backup); }
FRlmScreenPtr RlmScr_Backups(FRlmConfigureRef Last, FMCRealmsServerRef Server, int32 Slot) { return MakeShared<RlmBackup::FBackups>(MoveTemp(Last), MoveTemp(Server), Slot); }
