// MCRealmsScrRegion.cpp: RealmsPreferredRegionSelectionScreen (gui/screens/configuration): the region preference list of a realm.
#include "Gui/MCRealmsScreens.h"

struct FRlmX_region_Screen; struct FRlmX_region_List;

static const FMCRealmsRegionData* RlmX_region_QualityOf(const TArray<FMCRealmsRegionData>& Quality, const FMCRealmsRegion* Region)
{
	for (const FMCRealmsRegionData& D : Quality) if (D.Region == Region) return &D; // regionServiceQuality map lookup :141-143
	return nullptr;
}

struct FRlmX_region_Entry : FRlmEntry // RegionSelectionList.Entry :112-173
{
	FRlmX_region_Screen* Screen; FRlmX_region_List* List;
	FMCRealmsRegionPref RegionSelection; // :113 RealmsSettingsTab.RegionSelection (RealmsSettingsTab.java:292)
	FMCRichText Name; // :114
	FRlmX_region_Entry(FRlmX_region_Screen* InScreen, FRlmX_region_List* InList, const FMCRealmsRegionPref& InSel) : Screen(InScreen), List(InList), RegionSelection(InSel)
	{
		if (RegionSelection.Preference == 2) Name = RegionSelection.Region ? Rlm_T(RegionSelection.Region->Key) : Rlm_Lit(TEXT("")); // MANUAL :122-127, Component.empty() for a null region
		else Name = Rlm_T(RegionSelection.Preference == 0 ? TEXT("realms.configuration.region_preference.automatic_player") : TEXT("realms.configuration.region_preference.automatic_owner")); // :129 RegionSelectionPreference.java:11-12
	}
	virtual FString Narration() override;
	virtual void Draw(FRlmG& G, bool bHovered) override;
	virtual bool MouseClicked(const FRlmMouse& M, bool bDouble) override;
	virtual bool KeyPressed(const FRlmKey& K) override;
};

struct FRlmX_region_List : FRlmList // RegionSelectionList :85-174, ObjectSelectionList(minecraft, width, height - 77, 40, 16) :87-93
{
	FRlmX_region_Screen* Screen;
	FRlmX_region_List(FRlmX_region_Screen* InScreen); // defined below FRlmX_region_Screen, whose members it reads (:88-100)
	virtual void SetSelected(FRlmEntryPtr E) override; // :103-110
};

struct FRlmX_region_Screen : FRlmScreen // RealmsPreferredRegionSelectionScreen :23
{
	FRlmScreenPtr Parent; // :27
	TFunction<void(const FMCRealmsRegionPref&)> Apply; // :28 applySettings BiConsumer<RegionSelectionPreference, RealmsRegion>
	TArray<FMCRealmsRegionData> Quality; // :29 regionServiceQuality
	FMCRealmsRegionPref Selection; // :31 currentSelection
	TSharedPtr<FRlmX_region_List> List; // :30
	TSharedPtr<FRlmButton> DoneButton; // :32
	TSharedRef<FRlmFrameLayout> Layout = MakeShared<FRlmFrameLayout>(this); // :26
	FRlmX_region_Screen(FRlmScreenPtr InParent, TFunction<void(const FMCRealmsRegionPref&)> InApply, const TArray<FMCRealmsRegionData>& InQuality, const FMCRealmsRegionPref& InSelection)
		: FRlmScreen(Rlm_T(TEXT("mco.configure.world.region_preference.title"))), Parent(MoveTemp(InParent)), Apply(MoveTemp(InApply)), Quality(InQuality), Selection(InSelection) {} // REGION_SELECTION_LABEL :24, :34-45
	virtual void OnClose() override { Rlm_SetScreen(Parent); }
	virtual void Init() override
	{
		TSharedRef<FRlmLinear> HeaderRow = Rlm_Column(8); // :54 addToHeader(LinearLayout.vertical().spacing(8))
		HeaderRow->Default.AlignX(0.5f); // :55 defaultCellSetting().alignHorizontallyCenter()
		HeaderRow->Add(MakeShared<FRlmString>(Title)); // :56
		Layout->Header->Add(HeaderRow);
		const TSharedRef<FRlmX_region_List> NewList = MakeShared<FRlmX_region_List>(this);
		List = NewList;
		Layout->Contents->Add(NewList);
		TSharedRef<FRlmLinear> FooterRow = Rlm_Row(8); // :58 addToFooter(LinearLayout.horizontal().spacing(8))
		DoneButton = FooterRow->Add(MakeShared<FRlmButton>(Rlm_T(TEXT("gui.done")), [this] { OnDone(); })); // :59 CommonComponents.GUI_DONE
		FooterRow->Add(MakeShared<FRlmButton>(Rlm_T(TEXT("gui.cancel")), [this] { OnClose(); })); // :60 CommonComponents.GUI_CANCEL
		Layout->Footer->Add(FooterRow);
		FRlmEntryPtr Match; // :61 children().stream().filter(equals
		for (const FRlmEntryPtr& E : List->Items)
		{
			const TSharedPtr<FRlmX_region_Entry> SE = StaticCastSharedPtr<FRlmX_region_Entry>(E);
			if (SE->RegionSelection == Selection) { Match = E; break; }
		}
		List->SetSelected(Match);
		AddAll(*Layout); // :62 layout.visitWidgets(this::addRenderableWidget)
		Reposition(); // :63 repositionElements()
	}
	virtual void Reposition() override { Layout->Arrange(); if (List) List->UpdateSize(W, *Layout); } // :67-72 layout.arrangeElements(), list.updateSize(width, layout)
	void OnDone() { Apply(Selection); OnClose(); } // :74-77 applySettings.accept(preference, region), onClose
	void UpdateButtonValidity() { if (DoneButton && List) DoneButton->bActive = List->Selected != nullptr; } // :79-83 doneButton.active = list.getSelected() != null
};

FRlmX_region_List::FRlmX_region_List(FRlmX_region_Screen* InScreen) : FRlmList(true, InScreen->W, InScreen->H - 77, 40, 16), Screen(InScreen) // :88-92
{
	AddEntry(MakeShared<FRlmX_region_Entry>(Screen, this, FMCRealmsRegionPref{ 0, nullptr })); // AUTOMATIC_PLAYER :94
	AddEntry(MakeShared<FRlmX_region_Entry>(Screen, this, FMCRealmsRegionPref{ 1, nullptr })); // AUTOMATIC_OWNER :95
	for (const FMCRealmsRegionData& D : Screen->Quality) if (D.Region) AddEntry(MakeShared<FRlmX_region_Entry>(Screen, this, FMCRealmsRegionPref{ 2, D.Region })); // MANUAL per regionServiceQuality key :96-100
}

FString FRlmX_region_Entry::Narration()
{
	return MCRealms_Text(TEXT("narrator.select"), { MCTextString(Name) }); // getNarration :134-136
}

void FRlmX_region_Entry::Draw(FRlmG& G, bool bHovered)
{
	G.L.String(Name, CX() + 5, CY() + 2, -1); // :140 graphics.text(font, name, contentX + 5, contentY + 2, -1)
	if (RegionSelection.Region)
	{
		const FMCRealmsRegionData* D = RlmX_region_QualityOf(Screen->Quality, RegionSelection.Region); // :141-143 containsKey, getOrDefault UNKNOWN
		if (D) G.L.Sprite(MCRealms_QualityIcon(D->Quality), CRight() - 18, CY() + 2, 10, 8); // :144 blitSprite(TEXTURED, icon, contentRight - 18, contentY + 2, 10, 8), ServiceQuality.java:13-17
	}
}

bool FRlmX_region_Entry::MouseClicked(const FRlmMouse& M, bool bDouble)
{
	if (M.Button == 0) // :150 event.isLeftMouse()
	{
		List->SetSelected(StaticCastSharedRef<FRlmEntry>(AsShared()));
		if (bDouble) { Rlm_Click(); Screen->OnDone(); } // :152-155 playDownSound, onDone
		return true; // :157
	}
	return false; // :159
}

bool FRlmX_region_Entry::KeyPressed(const FRlmKey& K)
{
	if (K.Selection()) { Rlm_Click(); Screen->OnDone(); return true; } // :165-168 isSelection: playDownSound, onDone
	return FRlmEntry::KeyPressed(K); // :170 super.keyPressed(event)
}

void FRlmX_region_List::SetSelected(FRlmEntryPtr E)
{
	FRlmList::SetSelected(E); // :104 super.setSelected(selected)
	if (E) Screen->Selection = StaticCastSharedPtr<FRlmX_region_Entry>(E)->RegionSelection; // :105-107
	Screen->UpdateButtonValidity(); // :109
}

FRlmScreenPtr RlmScr_Region(FRlmScreenPtr Parent, TFunction<void(const FMCRealmsRegionPref&)> Apply, const TArray<FMCRealmsRegionData>& Quality, const FMCRealmsRegionPref& Current)
{
	return MakeShared<FRlmX_region_Screen>(MoveTemp(Parent), MoveTemp(Apply), Quality, Current); // new RealmsPreferredRegionSelectionScreen :34-45
}