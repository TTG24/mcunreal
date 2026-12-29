// The rules of one world of a Realm.
#include "Gui/MCRealmsPage.h"

namespace RlmSlot
{
struct FScreen final : FRlmPage
{
	FRlmConfigureRef Configure; FMCRealmsSlot Slot; EMCRealmsWorldType Type; FString Usual, Name; FMCRealmsOptions Now; static constexpr int32 MostGuarded = 16; // Usual: the name that a slot has by itself
	FScreen(FRlmConfigureRef C, const FMCRealmsSlot& S, EMCRealmsWorldType T, int32 Active) : FRlmPage(Rlm_T(TEXT("mco.configure.world.buttons.options")), C), Configure(C), Slot(S), Type(T), Usual(FMCRealmsOptions::DefaultSlotName(Active)), Name(S.Options.GetSlotName(Active)), Now(S.Options) { if (Now.Difficulty < 0 || Now.Difficulty > 3) Now.Difficulty = 2; if (Now.GameMode < 0 || Now.GameMode > 2) Now.GameMode = 0; if (Type != EMCRealmsWorldType::Normal) { Now.SpawnProtection = 0; Now.bForceGameMode = false; } }
	const TCHAR* Warning() const { return Type == EMCRealmsWorldType::AdventureMap ? TEXT("mco.configure.world.edit.subscreen.adventuremap") : Type == EMCRealmsWorldType::Inspiration ? TEXT("mco.configure.world.edit.subscreen.inspiration") : Type == EMCRealmsWorldType::Experience ? TEXT("mco.configure.world.edit.subscreen.experience") : nullptr; } FString Narration() override { return MCTextString(Title) + (Warning() ? TEXT(". ") + MCRealms_Text(Warning()) : FString()); }
	void Head() override { TSharedRef<FRlmLinear> C = Rlm_Column(8); C->Default.Center(); Layout.Header->Add(C); C->Add(MakeShared<FRlmString>(Title)); if (!Warning()) return; Layout.HeaderH = 58; C->Add(MakeShared<FRlmString>(Rlm_Color(Rlm_T(Warning()), RlmInk::Red))); }
	void Build() override
	{
		TSharedRef<FRlmGrid> G = MakeShared<FRlmGrid>(); G->RowGap = G->ColGap = 8; G->Default.Center(); Layout.Contents->Add(G); FRlmRows R(G, 2); const FMCRichText NameText = Rlm_T(TEXT("mco.configure.world.edit.slot.name")); TSharedRef<FRlmBox> Box = MakeShared<FRlmBox>(150, 20, NameText); Box->SetValue(Name.Equals(Usual) ? FString() : Name); Box->Responder = [this](const FString& V) { Name = V; }; R.Add(Named(NameText, Box), 2);
		auto Cycle = [&R](const TCHAR* Key, const TCHAR* Before, std::initializer_list<const TCHAR*> Of, int32& To) { TArray<FString> All; for (const TCHAR* O : Of) All.Add(FString(Before) + O); return R.Add(MakeShared<FRlmCycle>(Rlm_T(Key), All.Num(), To, [All](int32 V) { return Rlm_T(*All[V]); }, [&To](int32 V) { To = V; })); };
		TSharedRef<FRlmCycle> Hard = Cycle(TEXT("options.difficulty"), TEXT("options.difficulty."), { TEXT("peaceful"), TEXT("easy"), TEXT("normal"), TEXT("hard") }, Now.Difficulty), Mode = Cycle(TEXT("selectWorld.gameMode"), TEXT("selectWorld.gameMode."), { TEXT("survival"), TEXT("creative"), TEXT("adventure") }, Now.GameMode), Force = R.Add(Rlm_OnOff(Rlm_T(TEXT("mco.configure.world.forceGameMode")), Now.bForceGameMode, [this](bool b) { Now.bForceGameMode = b; }));
		TSharedRef<FRlmSlider> Guard = R.Add(MakeShared<FRlmSlider>(150, 20, FMath::Clamp(Now.SpawnProtection, 0, MostGuarded) / (double)MostGuarded, [](double V) { const int32 N = (int32)(V * MostGuarded); return Rlm_T(TEXT("options.generic_value"), { MCRealms_Text(TEXT("mco.configure.world.spawnProtection")), N ? LexToString(N) : MCRealms_Text(TEXT("options.off")) }); }, [this](double V) { Now.SpawnProtection = (int32)(V * MostGuarded); })); const bool bHard = Slot.IsHardcore(), bOwn = Type == EMCRealmsWorldType::Normal; Guard->bActive = bOwn; Force->bActive = bOwn && !bHard; Hard->bActive = Mode->bActive = !bHard;
		TSharedRef<FRlmLinear> F = Foot(); F->Add(Rlm_Button(Rlm_T(TEXT("gui.continue")), [this] { Save(); })); F->Add(BackButton(150, TEXT("gui.cancel")));
	}
	void Save() { FMCRealmsOptions O; const FMCRealmsOptions& Had = Slot.Options; const FMCRealmsOptions& Rules = Warning() ? Had : Now; O.SpawnProtection = Rules.SpawnProtection; O.bForceGameMode = Rules.bForceGameMode; O.Difficulty = Now.Difficulty; O.GameMode = Now.GameMode; O.SlotName = Name.Equals(Usual) ? FString() : Name; O.Version = Had.Version; O.Compatibility = Had.Compatibility; FMCRealmsSlot N = Slot; N.Options = O; Configure->SaveSlotSettings(N); }
};
}
FRlmScreenPtr RlmScr_SlotOptions(FRlmConfigureRef Parent, const FMCRealmsSlot& Slot, EMCRealmsWorldType Type, int32 ActiveSlot) { return MakeShared<RlmSlot::FScreen>(MoveTemp(Parent), Slot, Type, ActiveSlot); }
