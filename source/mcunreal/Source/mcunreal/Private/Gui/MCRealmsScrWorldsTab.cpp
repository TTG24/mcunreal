// MCRealmsScrWorldsTab.cpp: port of com/mojang/realmsclient/gui/screens/configuration/RealmsWorldsTab.java (RWT), the "Worlds" tab of the Realms configure
// screen, with com/mojang/realmsclient/gui/RealmsWorldSlotButton.java (RWSB), the four slot buttons inside it. R = java-src/c264.
#include "Gui/MCRealmsScreens.h"

// ---- RealmsWorldSlotButton (RWSB:21-196) extends Button ----
struct FRlmX_WorldsTab_Slot : FRlmButton // RWSB
{
	enum class EAction : uint8 { Nothing, SwitchSlot }; // Action (RWSB:153-156)
	static EAction GetAction(bool bActiveSlot, bool bEmpty, bool bExpired) { return bActiveSlot || (bEmpty && bExpired) ? EAction::Nothing : EAction::SwitchSlot; } // :79-81 activeSlot || empty && expired ? NOTHING : SWITCH_SLOT

	struct FState // State (RWSB:158-195)
	{
		FString SlotName, SlotVersion; // :159-160
		EMCRealmsCompat Compatibility = EMCRealmsCompat::Unverifiable; // :161
		int64 ImageId = -1; FString Image; bool bImage = false; // :162-163 imageId and the @Nullable image
		bool bEmpty = false, bMinigame = false; // :164-165
		EAction Action = EAction::Nothing; // :166
		bool bHardcore = false, bActiveSlot = false; // :167-168
		FState() = default; // default construction for the State member at :43; every field is overwritten by SetServerData in the button ctor before the first read
		FState(const FMCRealmsServer& S, int32 SlotIdx) // :170-194
		{
			bMinigame = SlotIdx == 4; // :171
			if (bMinigame)
			{
				SlotName = MCTextString(Rlm_T(TEXT("mco.worldSlot.minigame"))); // :173 MINIGAME.getString(); MINIGAME = translatable("mco.worldSlot.minigame") (:29)
				ImageId = S.MinigameId; Image = S.MinigameImage; bImage = S.bMinigameImage; // :174-175
				bEmpty = S.MinigameId == -1; // :176
				SlotVersion = TEXT(""); Compatibility = EMCRealmsCompat::Unverifiable; bHardcore = false; // :177-179
				bActiveSlot = S.IsMinigame(); // :180 isMinigameActive() = worldType == MINIGAME (RealmsServer.java:274-276)
			}
			else
			{
				const FMCRealmsSlot& Slot = S.Slot(SlotIdx); // :182
				SlotName = Slot.Options.GetSlotName(SlotIdx); ImageId = Slot.Options.TemplateId; Image = Slot.Options.TemplateImage; bImage = Slot.Options.bTemplateImage; // :183-185
				bEmpty = Slot.Options.bEmpty; SlotVersion = Slot.Options.Version; Compatibility = Slot.Options.Compatibility; // :186-188
				bHardcore = Slot.IsHardcore(); // :189
				bActiveSlot = S.ActiveSlot == SlotIdx && !S.IsMinigame(); // :190
			}
			Action = GetAction(bActiveSlot, bEmpty, S.bExpired); // :193
		}
	};

	int32 SlotIndex; // :31; configureWorldScreen (:30, :46) is only the tooltip screen check at :141-146, which holds structurally: FRlmWidget::Render shows a tooltip only while the widget is drawn (MCRealmsUi.cpp:95-100), and this tab is drawn only while the configure screen is open
	FState State; // :33
	TSharedPtr<FRlmString> Name; // :32 slotNameWidget

	FRlmX_WorldsTab_Slot(int32 InX, int32 InY, int32 InW, int32 InH, int32 InSlotIndex, FMCRealmsServerRef InServer) : FRlmButton(FMCRichText(), nullptr, InW, InH, InX, InY), SlotIndex(InSlotIndex) // :35-50; :45 super(x, y, width, height, CommonComponents.EMPTY, onPress, DEFAULT_NARRATION): the empty Msg and the empty Narration = gui.narrate.button (MCRealmsUi.cpp:107, Button.java:17)
	{
		SetServerData(InServer);
		Name = MakeShared<FRlmString>(Rlm_Lit(State.SlotName)); // :49
	}

	const FState& SetServerData(const FMCRealmsServerRef& ServerData) // :56-60
	{
		State = FState(*ServerData, SlotIndex); // :57
		SetTooltipAndNarration(State, ServerData->MinigameName); // :58 setTooltipAndNarration(state, serverData.minigameName)
		return State; // :59
	}

	void SetTooltipAndNarration(const FState& St, const FString& MinigameName) // :62-77
	{
		if (St.Action == EAction::SwitchSlot) Tooltip = St.bMinigame ? Rlm_T(TEXT("mco.configure.world.slot.tooltip.minigame")) : Rlm_T(TEXT("mco.configure.world.slot.tooltip")); // :63-69 with the tooltips at :27-28; set only, never cleared, and Rlm_T is never null
		FMCRichText Contents = Rlm_Lit(St.SlotName); // :71 slotContents = Component.literal(state.slotName)
		if (St.bMinigame && !MinigameName.IsEmpty()) Contents = Rlm_Add(Rlm_Add(Contents, Rlm_Lit(TEXT(" "))), Rlm_Lit(MinigameName)); // :72-74 append(SPACE).append(minigameName); SPACE = literal(" ") (CommonComponents.java:32-36); Java's null is the C++ empty
		SetMsg(Contents); // :76 setMessage(slotContents); narration only, the widget draws its own name at :129
	}

	virtual bool IsActive() const override { return State.Action != EAction::Nothing && FRlmWidget::IsActive(); } // :83-86

	virtual void DrawWidget(FRlmG& G) override // extractContents (:88-139); the Java override does not call super, so Button.Plain's default sprite and label (Button.java:133-137) are not drawn and the Msg set at :76 is narration only; handleCursor follows AbstractButton.java:32-35
	{
		const int32 PX = GetX(), PY = GetY(); // :90-91
		FString Texture; // :92
		if (State.bMinigame) Texture = Rlm_TemplateTexture(LexToString(State.ImageId), State.Image, State.bImage); // :93-94 worldTemplate(String.valueOf(imageId), image) (RealmsTextureManager.java:14-28)
		else if (State.bEmpty) Texture = TEXT("textures/gui/realms/empty_frame.png"); // :95-96 EMPTY_SLOT_LOCATION (:23)
		else if (State.bImage && State.ImageId != -1) Texture = Rlm_TemplateTexture(LexToString(State.ImageId), State.Image, State.bImage); // :97-98 image != null && imageId != -1L
		else if (SlotIndex == 1) Texture = TEXT("textures/gui/title/background/panorama_0.png"); // :99-100 DEFAULT_WORLD_SLOT_1 (:24)
		else if (SlotIndex == 2) Texture = TEXT("textures/gui/title/background/panorama_2.png"); // :101-102 DEFAULT_WORLD_SLOT_2 (:25)
		else if (SlotIndex == 3) Texture = TEXT("textures/gui/title/background/panorama_3.png"); // :103-104 DEFAULT_WORLD_SLOT_3 (:26)
		else Texture = TEXT("textures/gui/realms/empty_frame.png"); // :105-106
		int32 Color = -1; // :109
		if (!State.bActiveSlot) Color = -7434610; // :110-112 ARGB.colorFromFloat(1, 0.56, 0.56, 0.56) = 0xFF8E8E8E, Mth.floor(0.56*255) = 142 (ARGB.java:313-343)
		G.L.Texture(Texture, PX + 1, PY + 1, 0, 0, GetW() - 2, GetH() - 2, GetW() - 2, GetH() - 2, Color); /* the whole 74x74 picture stretched over the slot */ // :114 blit(TEXTURED, texture, x + 1, y + 1, 0, 0, width - 2, height - 2, 74, 74, 74, 74, color)
		if (Highlighted() && State.Action != EAction::Nothing) G.L.Sprite(TEXT("widget/slot_frame"), PX, PY, GetW(), GetH()); // :115-116 SLOT_FRAME_SPRITE (:22) with no colour; isHighlighted = AbstractWidget.java:223-230 = Highlighted() (MCRealmsUi.h:147)
		else if (State.bActiveSlot) G.L.Sprite(TEXT("widget/slot_frame"), PX, PY, GetW(), GetH(), -3355444); // :117-118 colorFromFloat(1, 0.8, 0.8, 0.8) = 0xFFCCCCCC, Mth.floor(0.8*255) = 204
		else G.L.Sprite(TEXT("widget/slot_frame"), PX, PY, GetW(), GetH(), -7434610); // :119-120 0.56 grey = 0xFF8E8E8E
		if (State.bHardcore) G.L.Sprite(TEXT("hud/heart/hardcore_full"), PX + 3, PY + 4, 9, 8); // :123-125 HARDCORE_MODE_SPRITE (RealmsMainScreen.java:96)
		Name->MaxW = GetW() - (State.bActiveSlot ? 2 : 0); Name->bScroll = true; // :127 setMaxWidth(getWidth() - (activeSlot ? 2 : 0), StringWidget.TextOverflow.SCROLLING)
		Name->SetPos(PX + GetW() / 2 - Name->GetW() / 2, PY + GetH() - 14); // :128 setPosition(getX() + getWidth()/2 - slotNameWidget.getWidth()/2, y + height - 14)
		Name->Render(G); // :129
		if (State.bActiveSlot) G.L.Centered(Rlm_VersionText(State.SlotVersion, State.Compatibility == EMCRealmsCompat::Compatible), PX + GetW() / 2, PY + GetH() + 2, -1); // :130-138 centeredText(font, getVersionComponent(slotVersion, compatibility.isCompatible()), x + width/2, y + height + 2, -1); isCompatible() = this == COMPATIBLE (RealmsServer.java:294-296)
		HandleCursor(); // AbstractButton.java:32-35
	}

	void UpdateSlotState(const FMCRealmsServerRef& ServerData) // :148-151
	{
		SetServerData(ServerData); // :149
		Name->SetMsg(Rlm_Lit(State.SlotName)); // :150 the raw slotName, unlike the minigame-suffixed message of :76
	}
};

// ---- RealmsWorldsTab (RWT:22-217) extends GridLayoutTab implements RealmsConfigurationTab ----
struct FRlmX_WorldsTab_Tab : FRlmConfigTab // RWT
{
	FRlmConfigureRef Configure; FMCRealmsServerRef Server; // :24, :26 configurationScreen and serverData; minecraft (:25, :34) is the screen itself here, so nothing to store
	TSharedPtr<FRlmButton> OptionsButton, BackupButton, ResetButton; // :27-29
	TArray<TSharedPtr<FRlmX_WorldsTab_Slot>> SlotButtons; // :30 slotButtonList

	FRlmX_WorldsTab_Tab(FRlmConfigureRef InConfigure, FMCRealmsServerRef InServer) : Configure(MoveTemp(InConfigure)), Server(MoveTemp(InServer)) // :32-35
	{
		Title = Rlm_T(TEXT("mco.configure.worlds.title")); // TITLE (:23); FRlmM_Configure sets the same on every tab (MCRealmsMain.cpp:270, 291-292)
		Layout->RowGap = 20; Layout->ColGap = 20; // :36 layout.spacing(20), spacing sets both ways
		FRlmRows Helper(Layout, 1); // :36 createRowHelper(1)
		const TSharedRef<FRlmGrid> SlotsGrid = MakeShared<FRlmGrid>(); SlotsGrid->RowGap = 16; SlotsGrid->ColGap = 16; // :37
		FRlmRows SlotRows(SlotsGrid, 4); // :37 createRowHelper(4)
		for (int32 I = 1; I < 5; ++I) { const TSharedRef<FRlmX_WorldsTab_Slot> B = CreateSlotButton(I); SlotButtons.Add(B); SlotRows.Add(B, 1, FRlmCell().BottomSide()); } // :38 slotButtonList.clear(): the array starts empty; :40-42 with LayoutSettings.defaults().alignVerticallyBottom()
		Helper.Add(SlotsGrid); // :44 helper.addChild(slots.getGrid()) in the default cell
		const TSharedRef<FRlmGrid> ButtonsGrid = MakeShared<FRlmGrid>(); ButtonsGrid->RowGap = 8; ButtonsGrid->ColGap = 8; // :45
		FRlmRows BtnRows(ButtonsGrid, 1); // :45 createRowHelper(1)
		OptionsButton = BtnRows.Add(MakeShared<FRlmButton>(Rlm_T(TEXT("mco.configure.world.buttons.options")), [this] { FMCRealmsSlot Copy = Server->Slot(Server->ActiveSlot); Copy.Options = Copy.Options.Copy(); Rlm_SetScreen(RlmScr_SlotOptions(Configure, Copy, Server->WorldType, Server->ActiveSlot)); }, 150, 20)); // RealmsSlot.java:31-33, RealmsWorldOptions.java:121-123
		BackupButton = BtnRows.Add(MakeShared<FRlmButton>(Rlm_T(TEXT("mco.configure.world.backup")), [this] { Rlm_SetScreen(RlmScr_Backups(Configure, Server->Copy(), Server->ActiveSlot)); }, 150, 20));
		ResetButton = BtnRows.Add(MakeShared<FRlmButton>(FMCRichText(), [this] { ResetButtonPressed(); }, 150, 20)); // :65 Button.builder(Component.empty()
		Helper.Add(ButtonsGrid, 1, FRlmCell().Center()); // :66 helper.addChild(buttons.getGrid(), LayoutSettings.defaults().alignHorizontallyCenter())
		BackupButton->bActive = true; // :67
		UpdateData(Server); // :68
	}

	void ResetButtonPressed() // :71-91
	{
		if (IsMinigame()) Rlm_SetScreen(RlmScr_SelectTemplate(Rlm_T(TEXT("mco.template.title.minigame")), [this, Configure = Configure](const FMCRealmsTemplate* T) { TemplateSelectionCallback(T); }, EMCRealmsWorldType::Minigame, nullptr)); // :72-79
		else Rlm_SetScreen(RlmScr_ResetForSlot(Configure, Server->Copy(), [this] { Rlm_SetScreen(Configure->NewScreen()); })); // :81-89 RealmsResetWorldScreen.forResetSlot(configurationScreen, serverData.copy(), () -> minecraft.execute(() -> setScreen(configurationScreen.getNewScreen()))); the reset screen holds Configure, and minecraft.execute is the game thread
	}

	void TemplateSelectionCallback(const FMCRealmsTemplate* T) // :93-101
	{
		if (T && T->Type == EMCRealmsWorldType::Minigame) // :94 worldTemplate != null && MINIGAME == worldTemplate.type()
		{
			Configure->StateChanged(); // :95 stateChanged first, the reverse of switchToFullSlot's order (:183-184)
			const FRlmScreenPtr NewScreen = Configure->NewScreen(); // :96 getNewScreen()
			Rlm_SetScreen(RlmScr_LongTask(NewScreen, { RlmTask_SwitchMinigame(Server->Id, *T, NewScreen) })); // :97
		}
		else Rlm_SetScreen(Configure); // :99 setScreen(configurationScreen)
	}

	bool IsMinigame() const { return Server->IsMinigame(); } // :103-105 isMinigame() = serverData.isMinigameActive() = worldType == MINIGAME (RealmsServer.java:274-276)

	virtual void OnSelected(FMCRealmsServerRef S) override { UpdateData(S); } // :107-110

	virtual void UpdateData(FMCRealmsServerRef S) override // :112-140
	{
		Server = S; // :114
		OptionsButton->bActive = !S->bExpired && !IsMinigame(); // :115
		ResetButton->bActive = !S->bExpired; // :116
		if (IsMinigame()) ResetButton->SetMsg(Rlm_T(TEXT("mco.configure.world.buttons.switchminigame"))); // :117-118
		else
		{
			const FMCRealmsSlot* Act = S->Slots.Find(S->ActiveSlot); // :120
			const bool bEmptySlot = Act && Act->Options.bEmpty; // :120 && slots.get(activeSlot).options.empty
			ResetButton->SetMsg(bEmptySlot ? Rlm_T(TEXT("mco.configure.world.buttons.newworld")) : Rlm_T(TEXT("mco.configure.world.buttons.resetworld"))); // :121-125
		}
		BackupButton->bActive = !IsMinigame(); // :128
		for (const TSharedPtr<FRlmX_WorldsTab_Slot>& B : SlotButtons) // :130-137
		{
			const FRlmX_WorldsTab_Slot::FState& St = B->SetServerData(S); // :131 state = realmsWorldSlotButton.setServerData(serverData)
			B->SetSize(St.bActiveSlot ? 80 : 50, St.bActiveSlot ? 80 : 50); // :132-136 setSize(80, 80) when activeSlot, else setSize(50, 50)
		}
		if (SlotButtons.IsValidIndex(S->ActiveSlot - 1)) SlotButtons[S->ActiveSlot - 1]->UpdateSlotState(S); // :139 slotButtonList.get(activeSlot - 1).updateSlotState(serverData); Java throws for -1, checked here
	}

	TSharedRef<FRlmX_WorldsTab_Slot> CreateSlotButton(int32 I) // :142-160
	{
		const TSharedRef<FRlmX_WorldsTab_Slot> B = MakeShared<FRlmX_WorldsTab_Slot>(0, 0, 80, 80, I, Server); // :143
		B->Press = [this, Raw = &B.Get(), I] // :143-159; the lambda belongs to the button and the button to SlotButtons, so Raw stays alive (TSharedRef::Get answers ObjectType&, so the address is what is captured); Java reads ((RealmsWorldSlotButton)button).getState() at click time
		{
			const FRlmX_WorldsTab_Slot::FState& St = Raw->State; // :144
			switch (St.Action) // :145-158; SWITCH_SLOT falls through to NOTHING and returns, default throws for an action that cannot exist
			{
			case FRlmX_WorldsTab_Slot::EAction::SwitchSlot:
				if (St.bMinigame) SwitchToMinigame(); // :147-148
				else if (St.bEmpty) SwitchToEmptySlot(I, Server); // :149-150 switchToEmptySlot
				else SwitchToFullSlot(I, Server); // :151-152
				break; // :154-155 the fall-through to NOTHING ends here
			case FRlmX_WorldsTab_Slot::EAction::Nothing:
				break; // :154-155 return
			}
		};
		return B; // :159
	}

	void SwitchToMinigame() // :162-173
	{
		Rlm_SetScreen(RlmScr_SelectTemplate(Rlm_T(TEXT("mco.template.title.minigame")), [this, Configure = Configure](const FMCRealmsTemplate* T) { TemplateSelectionCallback(T); }, EMCRealmsWorldType::Minigame, nullptr, { Rlm_Color(Rlm_T(TEXT("mco.minigame.world.info.line1")), -4539718), Rlm_Color(Rlm_T(TEXT("mco.minigame.world.info.line2")), -4539718) })); // :163-172; :168-170 List.of(...withColor(-4539718)) is the subtitle; Rlm_Color keeps the low 24 bits as withColor does
	}

	void SwitchToFullSlot(int32 SelectedSlot, FMCRealmsServerRef S) // :175-195; S is the serverData parameter, a snapshot taken at click time, captured as Java does
	{
		Rlm_SetScreen(RlmPopup_Info(Configure, Rlm_T(TEXT("mco.configure.world.slot.switch.question.line1")), [this, S, SelectedSlot](FRlmPopup&) // :176-181 RealmsPopups.infoPopupScreen(configurationScreen, translatable(...), popup -> ...); the popup holds Configure, so the tab stays alive
		{
			const FRlmScreenPtr NewScreen = Configure->NewScreen(); // :183 getNewScreen() before stateChanged, the reverse of templateSelectionCallback
			Configure->StateChanged(); // :184
			Rlm_SetScreen(RlmScr_LongTask(NewScreen, { RlmTask_SwitchSlot(S->Id, SelectedSlot, [NewScreen] { Rlm_SetScreen(NewScreen); }) })); // :185-191
		}));
	}

	void SwitchToEmptySlot(int32 SelectedSlot, FMCRealmsServerRef S) // :197-216; S is the serverData parameter, passed on un-copied, unlike forResetSlot (:86)
	{
		Rlm_SetScreen(RlmPopup_Info(Configure, Rlm_T(TEXT("mco.configure.world.slot.switch.question.line1")), [this, S, SelectedSlot](FRlmPopup&) // :198-203 infoPopupScreen(configurationScreen, translatable(...), var3 -> ...)
		{
			Configure->StateChanged(); // :205
			const FRlmScreenPtr ResetWorldScreen = RlmScr_ResetForEmptySlot(Configure, SelectedSlot, S, [this] { Rlm_SetScreen(Configure->NewScreen()); }); // :205-212 forEmptySlot(configurationScreen, selectedSlot, serverData, () -> minecraft.execute(() -> setScreen(configurationScreen.getNewScreen()))); the reset screen holds Configure
			Rlm_SetScreen(ResetWorldScreen); // :212
		}));
	}
};

FRlmConfigTabRef RlmTab_Worlds(FRlmConfigureRef Configure, FMCRealmsServerRef S) // MCRealmsScreens.h:67
{
	return MakeShared<FRlmX_WorldsTab_Tab>(MoveTemp(Configure), MoveTemp(S));
}