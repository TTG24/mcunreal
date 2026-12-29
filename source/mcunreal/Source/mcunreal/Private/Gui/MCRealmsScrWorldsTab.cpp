// The worlds of a Realm: three slots and one for minigames, and what to do with the one in use.
#include "Gui/MCRealmsPage.h"

namespace RlmWorlds
{
constexpr int32 Minigame = 4, Big = 80, Small = 50; constexpr uint32 Shade = 0xFF8E8E8E;
struct FSlot final : FRlmButton
{
	int32 Index; FString Name, Version, Picture; bool bEmpty = false, bHard = false, bOn = false, bFits = false, bCan = false; TSharedRef<FRlmString> Label = MakeShared<FRlmString>(FMCRichText()); // bOn: in use; bCan: a click does something
	explicit FSlot(int32 I) : FRlmButton(FMCRichText(), nullptr, Big, Big), Index(I) { Label->bScroll = true; } bool IsActive() const override { return bCan && FRlmWidget::IsActive(); }
	void Show(const FMCRealmsServer& S)
	{
		static const TCHAR* const Views[] = { TEXT("textures/gui/realms/empty_frame.png"), TEXT("textures/gui/title/background/panorama_0.png"), TEXT("textures/gui/title/background/panorama_2.png"), TEXT("textures/gui/title/background/panorama_3.png") };
		if (Index == Minigame) { Name = MCRealms_Text(TEXT("mco.worldSlot.minigame")); bEmpty = S.MinigameId == -1; bOn = S.IsMinigame(); Picture = Rlm_TemplateTexture(LexToString(S.MinigameId), S.MinigameImage, S.bMinigameImage); }
		else { const FMCRealmsSlot& O = S.Slot(Index); Name = O.Options.GetSlotName(Index); Version = O.Options.Version; bFits = O.Options.Compatibility == EMCRealmsCompat::Compatible; bEmpty = O.Options.bEmpty; bHard = O.IsHardcore(); bOn = S.ActiveSlot == Index && !S.IsMinigame(); Picture = !bEmpty && O.Options.bTemplateImage && O.Options.TemplateId != -1 ? Rlm_TemplateTexture(LexToString(O.Options.TemplateId), O.Options.TemplateImage, true) : FString(Views[bEmpty || Index > 3 ? 0 : Index]); }
		bCan = !bOn && !(bEmpty && S.bExpired); Tooltip = !bCan ? FMCRichText() : Rlm_T(Index == Minigame ? TEXT("mco.configure.world.slot.tooltip.minigame") : TEXT("mco.configure.world.slot.tooltip")); SetMsg(Rlm_Lit(Index == Minigame && S.MinigameName.Len() ? Name + TEXT(" ") + S.MinigameName : Name)); Label->SetMsg(Rlm_Lit(Name)); const int32 Size = bOn ? Big : Small; SetSize(Size, Size);
	}
	void DrawWidget(FRlmG& G) override
	{
		G.L.Texture(Picture, X + 1, Y + 1, 0, 0, W - 2, H - 2, W - 2, H - 2, bOn ? -1 : (int32)Shade); G.L.Sprite(TEXT("widget/slot_frame"), X, Y, W, H, Highlighted() && bCan ? -1 : bOn ? 0xFFCCCCCC : Shade); if (bHard) G.L.Sprite(TEXT("hud/heart/hardcore_full"), X + 3, Y + 4, 9, 8);
		Label->MaxW = W - (bOn ? 2 : 0); Label->SetPos(X + W / 2 - Label->GetW() / 2, Y + H - 14); Label->Render(G); if (bOn) G.L.Centered(Rlm_VersionText(Version, bFits), X + W / 2, Y + H + 2, -1); HandleCursor();
	}
};
struct FTab final : FRlmConfigTab
{
	FRlmConfigureRef Configure; FMCRealmsServerRef Server; TArray<TSharedRef<FSlot>> Slots; TSharedPtr<FRlmButton> Options, Backups, Other;
	FTab(FRlmConfigureRef C, FMCRealmsServerRef S) : Configure(C), Server(S)
	{
		Title = Rlm_T(TEXT("mco.configure.worlds.title")); Layout->RowGap = Layout->ColGap = 20; TSharedRef<FRlmLinear> Top = Rlm_Row(16), Low = Rlm_Column(8); for (int32 I = 1; I <= Minigame; ++I) { TSharedRef<FSlot> B = MakeShared<FSlot>(I); B->Press = [this, I] { Pick(I); }; Slots.Add(B); Top->Add(B, FRlmCell().BottomSide()); } Layout->Add(Top, 0, 0); Layout->Add(Low, 1, 0, FRlmCell().Center());
		Options = Low->Add(Rlm_Button(Rlm_T(TEXT("mco.configure.world.buttons.options")), [this] { FMCRealmsSlot O = Server->Slot(Server->ActiveSlot); O.Options = O.Options.Copy(); Rlm_SetScreen(RlmScr_SlotOptions(Configure, O, Server->WorldType, Server->ActiveSlot)); })); Backups = Low->Add(Rlm_Button(Rlm_T(TEXT("mco.configure.world.backup")), [this] { Rlm_SetScreen(RlmScr_Backups(Configure, Server->Copy(), Server->ActiveSlot)); }));
		Other = Low->Add(Rlm_Button(FMCRichText(), [this] { if (Server->IsMinigame()) Games({}); else Rlm_SetScreen(RlmScr_ResetForSlot(Configure, Server->Copy(), [this] { Rlm_SetScreen(Configure->NewScreen()); })); })); UpdateData(S);
	}
	void OnSelected(FMCRealmsServerRef S) override { UpdateData(S); }
	void UpdateData(FMCRealmsServerRef S) override
	{
		Server = S; const bool bGame = S->IsMinigame(); const FMCRealmsSlot* On = S->Slots.Find(S->ActiveSlot); Options->bActive = !S->bExpired && !bGame; Backups->bActive = !bGame; Other->bActive = !S->bExpired; Other->SetMsg(Rlm_T(bGame ? TEXT("mco.configure.world.buttons.switchminigame") : On && On->Options.bEmpty ? TEXT("mco.configure.world.buttons.newworld") : TEXT("mco.configure.world.buttons.resetworld"))); for (const TSharedRef<FSlot>& B : Slots) B->Show(*S);
	}
	void Games(const TArray<FMCRichText>& Notes) { Rlm_SetScreen(RlmScr_SelectTemplate(Rlm_T(TEXT("mco.template.title.minigame")), [this, C = Configure](const FMCRealmsTemplate* T) { if (!T || T->Type != EMCRealmsWorldType::Minigame) { Rlm_SetScreen(C); return; } C->StateChanged(); const FRlmScreenPtr To = C->NewScreen(); Rlm_SetScreen(RlmScr_LongTask(To, { RlmTask_SwitchMinigame(Server->Id, *T, To) })); }, EMCRealmsWorldType::Minigame, nullptr, Notes)); }
	void Pick(int32 I)
	{
		constexpr int32 Soft = 0xBABABA; if (I == Minigame) { Games({ Rlm_Color(Rlm_T(TEXT("mco.minigame.world.info.line1")), Soft), Rlm_Color(Rlm_T(TEXT("mco.minigame.world.info.line2")), Soft) }); return; }
		Rlm_SetScreen(RlmPopup_Info(Configure, Rlm_T(TEXT("mco.configure.world.slot.switch.question.line1")), [this, C = Configure, S = Server, I, bEmpty = Slots[I - 1]->bEmpty](FRlmPopup&) { C->StateChanged(); if (bEmpty) { Rlm_SetScreen(RlmScr_ResetForEmptySlot(C, I, S, [C] { Rlm_SetScreen(C->NewScreen()); })); return; } const FRlmScreenPtr To = C->NewScreen(); Rlm_SetScreen(RlmScr_LongTask(To, { RlmTask_SwitchSlot(S->Id, I, [To] { Rlm_SetScreen(To); }) })); }));
	}
};
}
FRlmConfigTabRef RlmTab_Worlds(FRlmConfigureRef Configure, FMCRealmsServerRef S) { return MakeShared<RlmWorlds::FTab>(MoveTemp(Configure), MoveTemp(S)); }
