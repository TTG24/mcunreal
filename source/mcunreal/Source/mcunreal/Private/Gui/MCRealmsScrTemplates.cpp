// MCRealmsScrTemplates.cpp: port of com/mojang/realmsclient/gui/screens/RealmsSelectWorldTemplateScreen.java (RST), the world template picker:
// the paginated fetch of the templates, the ObjectSelectionList of the entries and the select/trailer/cancel/publisher footer.
#include "Gui/MCRealmsScreens.h"
#include "Gui/MCGuiDraw.h" // MCGui_Width, for the text widths of RST:221,228,309
#include "MCUnreal.h"      // LogMCUnreal, for the LOGGER.error of RST:165

struct FRlmX_Templates_Screen;

// ---- RST:240-342 Entry, an ObjectSelectionList.Entry: not a container. The two ImageButtons are not list children either: the entry
// positions, renders and clicks them by hand (RST:310-318, 279-285), exactly as Java does. ----
struct FRlmX_Templates_Entry : FRlmEntry
{
	FRlmX_Templates_Screen* Scr;                                  // RST:273-276,280,284: the inner class reaches the outer screen
	FMCRealmsTemplate Tpl;                                        // RST:249,254 public final WorldTemplate template; the copy is what Selected and the callback point at (RST:273,276,376)
	TSharedPtr<FRlmImageButton> Website, Trailer;                 // RST:250-251 @Nullable websiteButton, trailerButton; the width of both is 15 (RST:256,263)
	FRlmX_Templates_Entry(FRlmX_Templates_Screen* InScr, const FMCRealmsTemplate& InTpl); // RST:253-268, defined below: it needs the complete screen
	virtual bool MouseClicked(const FRlmMouse& M, bool bDouble) override; // mouseClicked (RST:270-291), defined below
	virtual TArray<FRlmPtr> Parts() override { TArray<FRlmPtr> R; R.Add(Website); R.Add(Trailer); return R; } // tests
	virtual void Draw(FRlmG& G, bool) override;                   // extractContent (RST:293-328), defined below
	virtual FString Narration() override;                         // getNarration (RST:330-341), defined below
};

// ---- RST:344-392 WorldTemplateList, an ObjectSelectionList: bObjects true ----
struct FRlmX_Templates_List : FRlmList
{
	FRlmX_Templates_Screen* Scr; // RST:366-367,376-377: the inner class reaches the outer screen
	FRlmX_Templates_List(FRlmX_Templates_Screen* InScr, int32 InW, int32 InH, int32 InY) : FRlmList(true, InW, InH, InY, 46), Scr(InScr) {} // RST:349-358 super(minecraft, width, layout.getContentHeight(), layout.getHeaderHeight(), 46); the templates are added by the Init of the screen (RST:97)
	virtual int32 RowW() const override { return 300; }           // getRowWidth (RST:380-383)
	virtual void SetSelected(FRlmEntryPtr E) override;            // setSelected (RST:374-378), defined below: it needs the complete Entry
	virtual bool MouseClicked(const FRlmMouse& M, bool bDouble) override; // mouseClicked (RST:364-372), defined below
};

// ---- RST:41-393 RealmsSelectWorldTemplateScreen ----
struct FRlmX_Templates_Screen : FRlmScreen
{
	TFunction<void(const FMCRealmsTemplate*)> Callback; // RST:49 consumer callback; it receives null when nothing was chosen (RST:131)
	EMCRealmsWorldType WorldType;                       // RST:51 worldType
	TArray<FMCRichText> Subtitle;                       // RST:52 list<Component> subtitle
	TArray<FMCRealmsTemplate> StartTemplates;           // RST:83 alreadyFetched.templates(): the templates the list of the init (RST:97) starts with
	FMCRealmsTemplateList Start;                        // RST:79-85 the page the fetch starts from
	FRlmFrameLayout Layout;                             // RST:48
	TSharedPtr<FRlmX_Templates_List> List;              // RST:50 @Nullable worldTemplateList
	TSharedPtr<FRlmButton> Select, Trailer, Publisher;  // RST:53-55 selectButton, trailerButton, publisherButton
	const FMCRealmsTemplate* Selected = nullptr;        // RST:56 @Nullable selectedTemplate; it points at the Tpl of an entry, which the list owns
	FString CurrentLink;                                // RST:57 @Nullable currentLink: set in Render while a link segment is hovered, empty = null
	TArray<FRlmTextLine> NoTemplatesMessage;            // RST:58 @Nullable noTemplatesMessage; empty = null
	FRlmX_Templates_Screen(const FMCRichText& InTitle, TFunction<void(const FMCRealmsTemplate*)> InCallback, EMCRealmsWorldType InType, const FMCRealmsTemplateList* Fetched, const TArray<FMCRichText>& InSubtitle)
		: FRlmScreen(InTitle), Callback(MoveTemp(InCallback)), WorldType(InType), Subtitle(InSubtitle), Layout(this) // RST:69-88 super(title); the list of RST:79-85 and the fetch wait for the Init, because Ask needs the screen to exist (MCRealmsScrBackup.cpp:287 does the same)
	{
		if (Fetched) { StartTemplates = Fetched->Templates; Start = *Fetched; } // RST:83-84: the list starts with the templates of alreadyFetched and the fetch continues from its page
		else Start.Size = 10; // RST:80 RST:80-81 , WorldTemplatePaginatedList.java:15-17
	}
	virtual void Init() override;           // init (RST:90-107), defined below
	virtual void Render(FRlmG& G) override; // extractRenderState (RST:208-215), defined below
	virtual void Reposition() override;     // repositionElements (RST:109-113), defined below: it needs the complete List
	virtual void OnClose() override { if (Callback) Callback(nullptr); } // onClose (RST:129-132): only callback.accept(null), no setScreen here — the callback navigates (MCRealmsScrWorldsTab.cpp:134-143)
	virtual FString Narration() override { FString S = MCTextString(Title); for (const FMCRichText& Warning : Subtitle) S += TEXT("\n") + MCTextString(Warning); return S; } // getNarrationMessage (RST:115-121): joinLines(title + subtitle); joinLines joins with "\n" (CommonComponents.java:29,84)
	void UpdateButtonStates() { Publisher->bVisible = Selected && !Selected->Link.IsEmpty(); Trailer->bVisible = Selected && !Selected->Trailer.IsEmpty(); Select->bActive = Selected != nullptr; } // updateButtonStates (RST:123-127): link()/trailer() != null, an empty FString is the Java null (MCRealmsClient.h:91); select.active
	void SelectTemplate() { if (Selected && Callback) Callback(Selected); } // selectTemplate (RST:134-138): callback.accept(selectedTemplate) when it is not null
	void OnTrailer() { if (Selected && !Selected->Trailer.IsEmpty()) FRlmConfirmLink::Now(Self(), Selected->Trailer); } // onTrailer (RST:140-144): ConfirmLinkScreen.confirmLinkNow(this, trailer)
	void OnPublish() { if (Selected && !Selected->Link.IsEmpty()) FRlmConfirmLink::Now(Self(), Selected->Link); }       // onPublish (RST:146-150): ConfirmLinkScreen.confirmLinkNow(this, link)
	void Fetch(const FMCRealmsTemplateList& Page); // fetchTemplatesAsync (RST:152-198), defined below
};

// ---- FRlmX_Templates_Entry (RST:240-342) ----
FRlmX_Templates_Entry::FRlmX_Templates_Entry(FRlmX_Templates_Screen* InScr, const FMCRealmsTemplate& InTpl) : Scr(InScr), Tpl(InTpl) // RST:253-254: the screen is the implicit outer of the Java inner class
{
	if (!Tpl.Link.IsEmpty()) // RST:255 template.link() != null; an empty FString is the Java null (WorldTemplate.java:15 @Nullable URI link)
	{
		const FMCRichText Tip = Rlm_T(TEXT("mco.template.info.tooltip")); // RST:247 PUBLISHER_LINK_TOOLTIP
		Website = MakeShared<FRlmImageButton>(15, 15, TEXT("icon/link"), TEXT("icon/link_highlighted"), [this] { FRlmConfirmLink::Now(Scr->Self(), Tpl.Link); }, Tip); // RST:256-258: ImageButton(15, 15, WEBSITE_LINK_SPRITES, confirmLink(this, link), PUBLISHER_LINK_TOOLTIP); the sprites are RST:241-243; the component is the ImageButton message (ImageButton.java:15-22); the press is confirmLink, it runs at click time
		Website->Tooltip = Tip; // RST:259 setTooltip(Tooltip.create(PUBLISHER_LINK_TOOLTIP))
	}
	if (!Tpl.Trailer.IsEmpty()) // RST:262 (WorldTemplate.java:17 @Nullable URI trailer)
	{
		const FMCRichText Tip = Rlm_T(TEXT("mco.template.trailer.tooltip")); // RST:248 TRAILER_LINK_TOOLTIP
		Trailer = MakeShared<FRlmImageButton>(15, 15, TEXT("icon/video_link"), TEXT("icon/video_link_highlighted"), [this] { FRlmConfirmLink::Now(Scr->Self(), Tpl.Trailer); }, Tip); // RST:263-265; the sprites are RST:244-246
		Trailer->Tooltip = Tip; // RST:266
	}
}

bool FRlmX_Templates_Entry::MouseClicked(const FRlmMouse& M, bool bDouble) // mouseClicked (RST:270-291)
{
	if (M.Button != 0) return false; // RST:272,288-290: not event.isLeftMouse()
	Scr->Selected = &Tpl;            // RST:273 RST:273
	Scr->UpdateButtonStates();       // RST:274
	if (bDouble && IsFocused() && Scr->Callback) Scr->Callback(&Tpl); // RST:275-277: doubleClick &&
	if (Website.IsValid()) Website->MouseClicked(M, bDouble);         // RST:279-281: the result is ignored, as in Java
	if (Trailer.IsValid()) Trailer->MouseClicked(M, bDouble);         // RST:283-285
	return true; // RST:287
}

void FRlmX_Templates_Entry::Draw(FRlmG& G, bool) // extractContent (RST:293-328); RST:308 "
{
	G.L.Texture(Rlm_TemplateTexture(Tpl.Id, Tpl.Image, !Tpl.Image.IsEmpty()), CX() + 1, CY() + 1 + 1, 0, 0, 38, 38, 38, 38); // RST:295-306 blit(worldTemplate(id, image), contentX + 1, contentY + 1 + 1, 0, 0, 38, 38, 38, 38); image is @Nullable (WorldTemplate.java:16,32), the empty FString is the Java null
	G.L.Sprite(TEXT("widget/slot_frame"), CX(), CY() + 1, 40, 40);                                                           // RST:307 blitSprite(SLOT_FRAME_SPRITE, contentX, contentY + 1, 40, 40); the sprite is RST:43
	const int32 VersionW = MCGui_Width(Rlm_Lit(Tpl.Version));                                                               // RST:309 versionTextWidth = font.width(version)
	if (Website.IsValid()) { Website->SetPos(CRight() - VersionW - Website->GetW() - 10, CY()); Website->Render(G); }       // RST:310-313 setPosition(contentRight - versionTextWidth - getWidth() - 10, contentY) + extractRenderState
	if (Trailer.IsValid()) { Trailer->SetPos(CRight() - VersionW - Trailer->GetW() * 2 - 15, CY()); Trailer->Render(G); }   // RST:315-318: getWidth() * 2 - 15
	const int32 TextX = CX() + 45 + 20, TextY = CY() + 5;                                                                   // RST:320-321
	G.L.String(Rlm_Lit(Tpl.Name), TextX, TextY, -1);                                                                        // RST:322 name at -1
	G.L.String(Rlm_Lit(Tpl.Version), CRight() - VersionW - 5, TextY, -6250336);                                             // RST:323 version at -6250336
	G.L.String(Rlm_Lit(Tpl.Author), TextX, TextY + 9 + 5, -6250336);                                                        // RST:324 author at -6250336
	if (!Tpl.RecommendedPlayers.TrimStartAndEnd().IsEmpty()) G.L.String(Rlm_Lit(Tpl.RecommendedPlayers), TextX, CBottom() - 9 / 2 - 5, -8355712); // RST:325-327: isBlank; 9 / 2 is the
}

FString FRlmX_Templates_Entry::Narration() // getNarration (RST:330-341)
{
	// RST:332-339 entryName = joinLines(literal(name), translatable("mco.template.select.narrate.authors", author), literal(recommendedPlayers), translatable("mco.template.select.narrate.version", version)); joinLines joins with "\n" (CommonComponents.java:29,84)
	return MCNarrate_Text(TEXT("narrator.select"), { Tpl.Name + TEXT("\n") + MCRealms_Text(TEXT("mco.template.select.narrate.authors"), { Tpl.Author }) + TEXT("\n") + Tpl.RecommendedPlayers + TEXT("\n") + MCRealms_Text(TEXT("mco.template.select.narrate.version"), { Tpl.Version }) }); // RST:340 translatable("narrator.select", entryName)
}

// ---- FRlmX_Templates_List (RST:344-392); the ctor and getRowWidth are inline above, isEmpty (RST:385-387) is List->Items.Num() == 0 and getTemplates (RST:389-391) is the StartTemplates member ----
void FRlmX_Templates_List::SetSelected(FRlmEntryPtr E) // setSelected (RST:374-378)
{
	FRlmList::SetSelected(E);                                                                                             // RST:375 super.setSelected
	const FRlmX_Templates_Entry* TE = E.IsValid() ? static_cast<const FRlmX_Templates_Entry*>(E.Get()) : nullptr;        // every entry of this list is an FRlmX_Templates_Entry (RST:360-362 addEntry)
	Scr->Selected = TE ? &TE->Tpl : nullptr;                                                                              // RST:376 selectedTemplate = selected == null ? null : selected.template
	Scr->UpdateButtonStates();                                                                                            // RST:377
}

bool FRlmX_Templates_List::MouseClicked(const FRlmMouse& M, bool bDouble) // mouseClicked (RST:364-372)
{
	if (!Scr->CurrentLink.IsEmpty()) { FRlmConfirmLink::Now(Scr->Self(), Scr->CurrentLink); return true; } // RST:366-368: currentLink != null -> confirmLinkNow(this, currentLink), true; the empty FString is the Java null (Render sets it, RST:211,232)
	return FRlmArea::MouseClicked(M, bDouble);                                                                     // RST:370-371 super.mouseClicked
}

// ---- FRlmX_Templates_Screen (RST:41-393); the ctor, onClose, getNarrationMessage, updateButtonStates, selectTemplate, onTrailer and onPublish are inline above ----
void FRlmX_Templates_Screen::Init() // init (RST:90-107)
{
	Layout.HeaderH = 33 + Subtitle.Num() * (9 + 4);                                          // RST:92 setHeaderHeight(33 + subtitle.size() * (9 + 4))
	const TSharedRef<FRlmLinear> Header = Rlm_Column(4);                                     // RST:93 addToHeader(LinearLayout.vertical().spacing(4))
	Layout.Header->Add(Header);                                                              // RST:93
	Header->Default.Center();                                                                // RST:94 defaultCellSetting().alignHorizontallyCenter()
	Header->Add(MakeShared<FRlmString>(Title));                                              // RST:95 RST:95
	for (const FMCRichText& Warning : Subtitle) Header->Add(MakeShared<FRlmString>(Warning)); // RST:96 subtitle.forEach(warning ->
	List = MakeShared<FRlmX_Templates_List>(this, W, Layout.ContentH(), Layout.HeaderH);    // RST:97 RST:97 , RST:350-356
	for (const FMCRealmsTemplate& T : StartTemplates) List->AddEntry(MakeShared<FRlmX_Templates_Entry>(this, T)); // RST:97 getTemplates() (RST:389-391) + RST:357 templates.forEach(this::addEntry) + RST:360-362; Java recreates the list here from the ctor one (RST:80,83), the port keeps them in StartTemplates
	Layout.Contents->Add(List.ToSharedRef());                                                // RST:97 addToContents
	const TSharedRef<FRlmLinear> Row = Rlm_Row(8);                                          // RST:98 addToFooter(LinearLayout.horizontal().spacing(8))
	Layout.Footer->Add(Row);                                                                 // RST:98
	Row->Default.Center();                                                                   // RST:99 defaultCellSetting().alignHorizontallyCenter()
	Trailer = Row->Add(Rlm_Button(Rlm_T(TEXT("mco.template.button.trailer")), [this] { OnTrailer(); }, 100));     // RST:100; TRAILER_BUTTON_NAME (RST:45); .width(100)
	Select = Row->Add(Rlm_Button(Rlm_T(TEXT("mco.template.button.select")), [this] { SelectTemplate(); }, 100));  // RST:101; SELECT_BUTTON_NAME (RST:44)
	Row->Add(Rlm_Button(Rlm_T(TEXT("gui.cancel")), [this] { OnClose(); }, 100));                        // RST:102; CommonComponents.GUI_CANCEL = translatable("gui.cancel") (CommonComponents.java:11); not stored, as in Java
	Publisher = Row->Add(Rlm_Button(Rlm_T(TEXT("mco.template.button.publisher")), [this] { OnPublish(); }, 100)); // RST:103; PUBLISHER_BUTTON_NAME (RST:46)
	UpdateButtonStates();                                                                     // RST:104
	AddAll(Layout);                                                                          // RST:105 layout.visitWidgets(addRenderableWidget)
	Reposition();                                                                            // RST:106 repositionElements()
	Fetch(Start);                                                                            // RST:81,84 fetchTemplatesAsync: Java starts it in the ctor, but Ask needs the screen to exist, so it starts here (MCRealmsScrBackup.cpp:287 does the same)
}

void FRlmX_Templates_Screen::Reposition() // repositionElements (RST:109-113)
{
	if (List.IsValid()) List->UpdateSize(W, Layout); // RST:111
	Layout.Arrange();                                // RST:112 layout.arrangeElements()
}

void FRlmX_Templates_Screen::Render(FRlmG& G) // extractRenderState (RST:208-215) + extractMultilineMessage (RST:217-238)
{
	FRlmScreen::Render(G); // RST:210 super.extractRenderState
	CurrentLink.Reset();   // RST:211 currentLink = null; the empty FString is the Java null
	if (!NoTemplatesMessage.Num()) return; // RST:212-214: only when noTemplatesMessage != null
	for (int32 i = 0; i < NoTemplatesMessage.Num(); ++i) // RST:218
	{
		const FRlmTextLine& Line = NoTemplatesMessage[i]; // RST:219 line = noTemplatesMessage.get(i)
		const int32 LineY = 40 + (4 + i) * 13;            // RST:220 lineY = row(4 + i); row(i) = 40 + i * 13 (RealmsScreen.java:28-30)
		int32 LineWidth = 0;                              // RST:221 lineWidth = the sum of font.width(s.renderedText()) over the segments
		for (const FRlmSegment& S : Line) LineWidth += MCGui_Width(Rlm_Lit(S.Text));
		int32 StartX = W / 2 - LineWidth / 2; // RST:222 startX = this.width / 2 - lineWidth / 2
		for (const FRlmSegment& S : Line)     // RST:224
		{
			const int32 Color = S.IsLink() ? -13408581 : -1; // RST:225 color = segment.isLink() ? -13408581 : -1
			G.L.String(Rlm_Lit(S.Text), StartX, LineY, Color); // RST:226-227 graphics.text(font, segment.renderedText(), startX, lineY, color)
			const int32 EndX = StartX + MCGui_Width(Rlm_Lit(S.Text)); // RST:228 endX = startX + font.width(text)
			if (S.IsLink() && G.MouseX() > StartX && G.MouseX() < EndX && G.MouseY() > LineY - 3 && G.MouseY() < LineY + 8) // RST:229: the strict inequalities, as in Java
			{
				G.Tip({ Rlm_Lit(S.LinkUrl) }); // RST:230-231 setTooltipForNextFrame(Component.literal(linkUrl.toString()), mouseX, mouseY); the cursor position is where the tooltip is drawn
				CurrentLink = S.LinkUrl;       // RST:232 currentLink = linkUrl
			}
			StartX = EndX; // RST:235
		}
	}
}

void FRlmX_Templates_Screen::Fetch(const FMCRealmsTemplateList& Page) // fetchTemplatesAsync (RST:152-198) + fetchTemplates (RST:200-206)
{
	// RST:153-197: the nonCriticalIoPool thread with the while loop is the Ask: Work on a worker thread, Done on the game thread and only while this screen is
	// open; the RealmsServiceException of RST:160,164,203-205 is any FMCRealmsFail. The Fetch(V) at the end is the "return currentPage" of RST:189.
	MCRealms_Call<FMCRealmsTemplateList>( // minecraft.submit: the pages go on while a link question is open
		[Page, Type = WorldType](FMCRealmsClient& C, FMCRealmsFail& F) { return C.FetchTemplates(Page.Page + 1, Page.Size, Type, F); }, // RST:202 client.fetchWorldTemplates(paginatedList.page() + 1, paginatedList.size(), worldType); Page and Size come from the server response (MCRealmsClient.cpp:305)
		[this, W0 = TWeakPtr<FRlmNode>(AsShared())](FMCRealmsTemplateList& V, FMCRealmsFail& F)
		{
			const TSharedPtr<FRlmNode> Keep = W0.Pin(); if (!Keep) return;
			if (F) // RST:164 result.right().isPresent()
			{
				UE_LOG(LogMCUnreal, Error, TEXT("Couldn't fetch templates")); // RST:165 LOGGER.error("Couldn't fetch templates", e)
				if (List->Items.Num() == 0) NoTemplatesMessage = Rlm_Decompose(MCRealms_Text(TEXT("mco.template.select.failure")), {}); // RST:166-168: isEmpty (RST:385-387); decompose(I18n.get("mco.template.select.failure"))
				return;                                                        // RST:170 return null: the while loop stops
			}
			for (const FMCRealmsTemplate& T : V.Templates) List->AddEntry(MakeShared<FRlmX_Templates_Entry>(this, T)); // RST:172-176: addEntry for each template of the page
			if (V.Templates.IsEmpty())
			{
				if (List->Items.Num() == 0) // RST:178-179: the page is empty and the list is still empty
				{
					const FString WithoutLink = MCRealms_Text(TEXT("mco.template.select.none"), { TEXT("%link") }); // RST:180 I18n.get("mco.template.select.none", "%link")
					const TArray<FRlmSegment> Link = { { MCRealms_Text(TEXT("mco.template.select.none.linkTitle")), TEXT("https://aka.ms/MinecraftRealmsContentCreator") } }; // RST:181-183 LineSegment.link(I18n.get(...), CommonLinks.REALMS_CONTENT_CREATION); the URL is CommonLinks.java:29 (m264; c264 imports it at RST:36)
					NoTemplatesMessage = Rlm_Decompose(WithoutLink, Link); // RST:184
				}
				return; // RST:187 return null: the loop stops
			}
			Fetch(V); // RST:188-189 return currentPage: the loop fetches the next page
		});
}

FRlmScreenPtr RlmScr_SelectTemplate(const FMCRichText& InTitle, TFunction<void(const FMCRealmsTemplate*)> InCallback, EMCRealmsWorldType InType, const FMCRealmsTemplateList* Fetched, const TArray<FMCRichText>& InSubtitle)
{
	return MakeShared<FRlmX_Templates_Screen>(InTitle, MoveTemp(InCallback), InType, Fetched, InSubtitle); // RST:60-88, RST:60-67
}