// MCRealmsScrBrokenWorld.cpp: port of com/mojang/realmsclient/gui/screens/RealmsBrokenWorldScreen.java (RBW). R = java-src/c264.
#include "Gui/MCRealmsScreens.h"
#include "MCUnreal.h" // LogMCUnreal, for the LOGGER.error of RBW:182,208

static int32 RlmX_BrokenWorld_Row(int32 I) { return 40 + I * 13; } // RealmsScreen.row (RealmsScreen.java:28-30)
static int32 RlmX_BrokenWorld_Channel(float V) { return FMath::Clamp(FMath::FloorToInt(V * 255.f), 0, 255); } // ARGB.as8BitChannel = Mth.floor(value * 255.0F) (ARGB.java:341-343)

struct FRlmX_BrokenWorld_Screen : FRlmScreen // RBW:34 extends RealmsScreen
{
	FRlmScreenPtr Last; // :38 lastScreen
	FMCRealmsServerRef Server; // :39 @Nullable RealmsServer serverData; the empty shared pointer is the Java null
	int64 ServerId; // :40 serverId
	TArray<FMCRichText> Messages; // :41-42 message, Component[2]
	int32 LeftX = 0; // :44 leftX
	TArray<int32> DownloadedSlots; // :45 slotsThatHasBeenDownloaded, List<Integer>
	int32 AnimTick = 0; // :46 animTick

	FRlmX_BrokenWorld_Screen(FRlmScreenPtr InLast, int64 InServerId, bool bMinigame) : FRlmScreen(bMinigame ? Rlm_T(TEXT("mco.brokenworld.minigame.title")) : Rlm_T(TEXT("mco.brokenworld.title"))), Last(MoveTemp(InLast)), ServerId(InServerId) // :48-52; the isMinigame parameter only picks the title, isMinigame() itself reads serverData (:218-220)
	{
		Messages = { Rlm_T(TEXT("mco.brokenworld.message.line1")), Rlm_T(TEXT("mco.brokenworld.message.line2")) }; // :41-42 Component.translatable("mco.brokenworld.message.line1"/"line2")
	}

	virtual void Init() override // :54-63
	{
		LeftX = GetW() / 2 - 150; // :56
		Add(MakeShared<FRlmButton>(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }, 150, 20, (GetW() - 150) / 2, RlmX_BrokenWorld_Row(13) - 5)); // :57 CommonComponents.GUI_BACK = translatable("gui.back") (CommonComponents.java:18); bounds((width - 150) / 2, row(13) - 5, 150, 20)
		if (!Server) FetchServerData(ServerId); // :58-59 serverData == null ->
		else AddButtons(); // :60-62
	}

	virtual FString Narration() override { FString S = MCTextString(Title); for (const FMCRichText& M : Messages) S += TEXT(" ") + MCTextString(M); return S; } // :65-68 getNarrationMessage = ComponentUtils.formatList([title, message...], SPACE) appends the values with the separator (ComponentUtils.java:116-138); SPACE = literal(" ") (CommonComponents.java:32)

	void AddButtons() // :70-105
	{
		for (const auto& E : Server->Slots) // :71 serverData.slots.entrySet()
		{
			const int32 Slot = E.Key; // :72 entry.getKey()
			const bool bCanPlay = Slot != Server->ActiveSlot || Server->IsMinigame(); // :73 slot != serverData.activeSlot || serverData.isMinigameActive() = worldType == MINIGAME (RealmsServer.java:274-276)
			TSharedPtr<FRlmButton> PlayOrDownload; // :74 playOrDownloadButton
			if (bCanPlay) // :75-85
			{
				PlayOrDownload = MakeShared<FRlmButton>(Rlm_T(TEXT("mco.brokenworld.play")), [this, Slot] { Rlm_SetScreen(RlmScr_LongTask(Last, { RlmTask_SwitchSlot(Server->Id, Slot, [S = StaticCastSharedRef<FRlmX_BrokenWorld_Screen>(AsShared())] { S->DoSwitchOrReset(); }) })); }, 80, 20, FramePositionX(Slot), RlmX_BrokenWorld_Row(8)); // :37
				PlayOrDownload->bActive = !Server->Slot(Slot).Options.bEmpty; // :84 playOrDownloadButton.active = !
			}
			else // :86-95
			{
				PlayOrDownload = MakeShared<FRlmButton>(Rlm_T(TEXT("mco.brokenworld.download")), [this, Slot] { Rlm_SetScreen(RlmPopup_Info(Self(), Rlm_T(TEXT("mco.configure.world.restore.download.question.line1")), [this, Slot](FRlmPopup&) { DownloadWorld(Slot); })); }, 80, 20, FramePositionX(Slot), RlmX_BrokenWorld_Row(8)); // :86-95 setScreen(RealmsPopups.infoPopupScreen(this, translatable("mco.configure.world.restore.download.question.line1")
			}
			if (DownloadedSlots.Contains(Slot)) // :98 slotsThatHasBeenDownloaded.contains(slot)
			{
				PlayOrDownload->bActive = false; // :99
				PlayOrDownload->SetMsg(Rlm_T(TEXT("mco.brokenworld.downloaded"))); // :100 setMessage(translatable("mco.brokenworld.downloaded"))
			}
			Add(PlayOrDownload.ToSharedRef()); // :103 addRenderableWidget(playOrDownloadButton)
		}
	}

	virtual void Tick() override { ++AnimTick; } // :107-110 tick: this.animTick++

	virtual void Render(FRlmG& G) override // :112-150 extractRenderState
	{
		FRlmScreen::Render(G); // :114 super.extractRenderState(graphics)
		G.L.Centered(Title, GetW() / 2, 17, -1); // :115 centeredText(this.font, this.title, this.width / 2, 17, -1)
		for (int32 I = 0; I < Messages.Num(); ++I) G.L.Centered(Messages[I], GetW() / 2, RlmX_BrokenWorld_Row(-1) + 3 + I * 12, -6250336); // :117-119 centeredText(message[i], width / 2, row(-1) + 3 + i * 12, -6250336); -6250336 = 0xFFA0A0A0, opaque so negative
		if (!Server) return; // :121 serverData != null
		for (const auto& E : Server->Slots) // :122 serverData.slots.entrySet()
		{
			const FMCRealmsOptions& O = E.Value.Options; // :123 entry.getValue().options
			const bool bTempl = O.bTemplateImage && O.TemplateId != -1; // :123 templateImage != null && templateId != -1L; bTemplateImage marks the Java null (MCRealmsClient.h:47)
			ExtractSlotFrame(G, FramePositionX(E.Key), RlmX_BrokenWorld_Row(1) + 5, Server->ActiveSlot == E.Key && !IsMinigame(), Rlm_Lit(O.GetSlotName(E.Key)), E.Key, bTempl ? O.TemplateId : -1, bTempl ? &O.TemplateImage : nullptr, O.bEmpty); // :124-147 both branches differ only in templateId/templateImage vs -1L/null; active = activeSlot == key && !isMinigame(), text = options.getSlotName(key) (:129,:142), y = row(1) + 5
		}
	}

	int32 FramePositionX(int32 I) const { return LeftX + (I - 1) * 110; } // :152-154 getFramePositionX: this.leftX + (i - 1) * 110

	void ExtractSlotFrame(FRlmG& G, int32 FrameX, int32 FrameY, bool bActive, const FMCRichText& Text, int32 SlotIndex, int64 ImageId, const FString* Image, bool bEmpty) // :222-259 extractSlotFrame(graphics, x, y, active, text, i, imageId, @Nullable image, empty); FrameX/FrameY because X/Y would hide the FRlmNode members
	{
		FString Texture; // :233 Identifier texture
		if (bEmpty) Texture = TEXT("textures/gui/realms/empty_frame.png"); // :234-235 EMPTY_SLOT_LOCATION (RealmsWorldSlotButton.java:23)
		else if (Image && ImageId != -1) Texture = Rlm_TemplateTexture(LexToString(ImageId), *Image, true); // :236-237 image != null && imageId != -1L -> worldTemplate(String.valueOf(imageId), image) (RealmsTextureManager.java); Image is given only with bTemplateImage, so true
		else if (SlotIndex == 1) Texture = TEXT("textures/gui/title/background/panorama_0.png"); // :238-239 DEFAULT_WORLD_SLOT_1 (RealmsWorldSlotButton.java:24)
		else if (SlotIndex == 2) Texture = TEXT("textures/gui/title/background/panorama_2.png"); // :240-241 DEFAULT_WORLD_SLOT_2 (:25)
		else if (SlotIndex == 3) Texture = TEXT("textures/gui/title/background/panorama_3.png"); // :242-243 DEFAULT_WORLD_SLOT_3 (:26)
		else Texture = Rlm_TemplateTexture(LexToString(Server->MinigameId), Server->MinigameImage, Server->bMinigameImage); // :244-245 worldTemplate
		if (bActive) // :248-251
		{
			const float C = 0.9f + 0.1f * (float)FMath::Cos((double)(AnimTick * 0.2f)); // :249 0.9F + 0.1F * Mth.cos(this.animTick * 0.2F); the product is float as in Java, Mth.cos takes the double (Mth.java:60-62)
			const int32 Gr = RlmX_BrokenWorld_Channel(C); // :250 ARGB.colorFromFloat(1.0F, c, c, c) = color(255, floor(c * 255) three times) (ARGB.java:70-72,313-315,341-343)
			const int32 Col = -16777216 | (Gr << 16) | (Gr << 8) | Gr; // 0xFF000000 | the grey; opaque, so negative, never tested with >= 0
			G.L.Texture(Texture, FrameX + 3, FrameY + 3, 0, 0, 74, 74, 74, 74, Col); // :250 blit(GuiPipeline.TEXTURED, texture, x + 3, y + 3, 0.0F, 0.0F, 74, 74, 74, 74, 74, 74, color)
			G.L.Sprite(TEXT("widget/slot_frame"), FrameX, FrameY, 80, 80); // :251 blitSprite(TEXTURED, SLOT_FRAME_SPRITE, x, y, 80, 80); SLOT_FRAME_SPRITE = "widget/slot_frame" (:35), no colour
		}
		else // :252-256
		{
			const int32 Col = -7434610; // :253 ARGB.colorFromFloat(1.0F, 0.56F, 0.56F, 0.56F) = 0xFF8E8E8E, Mth.floor(0.56 * 255) = 142 (as MCRealmsScrWorldsTab.cpp:82)
			G.L.Texture(Texture, FrameX + 3, FrameY + 3, 0, 0, 74, 74, 74, 74, Col); // :254 blit(TEXTURED, texture, x + 3, y + 3, 0, 0, 74, 74, 74, 74, 74, 74, color)
			G.L.Sprite(TEXT("widget/slot_frame"), FrameX, FrameY, 80, 80, Col); // :255 blitSprite(TEXTURED, SLOT_FRAME_SPRITE, x, y, 80, 80, color) with the colour
		}
		G.L.Centered(Text, FrameX + 40, FrameY + 66, -1); // :258 centeredText(this.font, text, x + 40, y + 66, -1)
	}

	bool IsMinigame() const { return Server && Server->IsMinigame(); } // :218-220 serverData != null && serverData.isMinigameActive()

	void FetchServerData(int64 Realm) // :160-168 fetchServerData(realmId); the supplyAsync of :161-167 is the Ask: Work on a worker thread, Done on the game thread and only while this is the open screen
	{
		Ask<FMCRealmsServerRef>(
			[Realm](FMCRealmsClient& C, FMCRealmsFail& F) { return C.GetOwnRealm(Realm, F); }, // :161-162 RealmsUtil.supplyAsync(client -> client.getOwnRealm(realmId), openScreenAndLogOnFailure(this::createErrorScreen, "Couldn't get own world"))
			[this](FMCRealmsServerRef& V, FMCRealmsFail& F)
			{
				if (F) { UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Couldn't get own world")); Rlm_SetScreen(RlmScr_Error(F, Last)); return; } // :162 the failure opens createErrorScreen (:156-158) = RealmsGenericErrorScreen
				Server = V; // :164
				AddButtons();
			});
	}

	void DoSwitchOrReset() // :170-190; the new Thread of :171-189 is a worker call and its minecraft.execute of :175-176,:180,:183 are game-thread answers, so MCRealms_Call without the Ask gate; this runs on the game thread already (the task callback, MCRealmsScreens.h:45)
	{
		if (Server->State == EMCRealmsState::Closed) // :174
		{
			const FRlmScreenPtr S = Self(); // :176 the long task screen and its task hold this, as Java's captures of this do
			Rlm_SetScreen(RlmScr_LongTask(S, { RlmTask_Open(Server, S, true) }));
			return;
		}
		const int64 Realm = ServerId; // :179 this.serverId
		const auto S = StaticCastSharedRef<FRlmX_BrokenWorld_Screen>(AsShared()); // the answer runs whatever the open screen is, like Java's minecraft.execute at :180,:183; downcast because the answer reads Last (:157)
		MCRealms_Call<FMCRealmsServerRef>(
			[Realm](FMCRealmsClient& C, FMCRealmsFail& F) { return C.GetOwnRealm(Realm, F); }, // :171,187-188
			[S](FMCRealmsServerRef& V, FMCRealmsFail& F)
			{
				if (F) { UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Couldn't get own world")); Rlm_SetScreen(RlmScr_Error(F, S->Last)); } // :181-184 LOGGER.error("Couldn't get own world", e) + :156-158
				else RlmMain_Play(V, S); // :180 RealmsMainScreen.play(ownRealm, this) (RealmsMainScreen.java:593-595)
			});
	}

	void DownloadWorld(int32 Slot) // :192-211; Java blocks the game thread on requestDownloadInfo of :196, the port asks on a worker and the answer replaces the popup as the setScreen of :206,:209 does
	{
		const auto S = StaticCastSharedRef<FRlmX_BrokenWorld_Screen>(AsShared()); // the strong reference keeps this alive while the answer is on its way, as Java's synchronous call and captures do; downcast because the answer reads Server, DownloadedSlots, AddButtons (:146)
		const int64 Realm = Server->Id; // :196
		MCRealms_Call<FMCRealmsDownloadInfo>(
			[Realm, Slot](FMCRealmsClient& C, FMCRealmsFail& F) { return C.RequestDownloadInfo(Realm, Slot, F); }, // :193,196 RealmsClient.getOrCreate()
			[S, Slot](FMCRealmsDownloadInfo& V, FMCRealmsFail& F)
			{
				if (F) { UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Couldn't download world data")); Rlm_SetScreen(RlmScr_Error(F, S)); return; } // :207-210 LOGGER.error("Couldn't download world data", e) +
				Rlm_SetScreen(RlmScr_Download(S, V, S->Server->WorldName(Slot), [S, Slot](bool bResult) // :197-206
				{
					if (bResult) { S->DownloadedSlots.Add(Slot); S->ClearWidgets(); S->AddButtons(); } // :199-202 slotsThatHasBeenDownloaded.add(slotId), clearWidgets(), addButtons(); Java stays on this screen, the download screen's onClose returns to it (MCRealmsUpload.cpp:428)
					else Rlm_SetScreen(S); // :203-204 setScreen(this)
				}));
			});
	}

	virtual void OnClose() override { Rlm_SetScreen(Last); }
};

FRlmScreenPtr RlmScr_BrokenWorld(FRlmScreenPtr Last, int64 ServerId, bool bMinigame) // MCRealmsScreens.h:79; opened from MCRealmsTasks.cpp:196
{
	return MakeShared<FRlmX_BrokenWorld_Screen>(MoveTemp(Last), ServerId, bMinigame);
}