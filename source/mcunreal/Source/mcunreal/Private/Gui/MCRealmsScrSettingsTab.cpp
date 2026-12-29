// MCRealmsScrSettingsTab.cpp: RealmsSettingsTab.java (RST), the settings tab of RealmsConfigureWorldScreen (gui/screens/configuration).
#include "Gui/MCRealmsScreens.h"
#include "Player/MCOptions.h"   // FMCOption, only as the carrier of the IntRange for the existing slider mapping
#include "Gui/MCOptionsList.h"  // MCOptionToSlider / MCOptionFromSlider (EXISTS MCOptionsList.h:56-57)

// CommonLayouts.labeledElement (CommonLayouts.java:18-23): vertical LinearLayout spacing 4, StringWidget label above the element.
static TSharedRef<FRlmLinear> RlmX_SettingsTab_Labeled(const FMCRichText& Label, const TSharedRef<FRlmNode>& Element)
{
	TSharedRef<FRlmLinear> L = Rlm_Column(4); // CommonLayouts.java:19
	L->Add(MakeShared<FRlmString>(Label));    // CommonLayouts.java:20
	L->Add(Element);                          // CommonLayouts.java:21
	return L;
}

// The IntRange slider mapping EXISTS as MCOptionToSlider/MCOptionFromSlider (MCOptionsList.h:56-57 = IntRangeBase.toSliderValue/fromSliderValue, OptionInstance.java:336-350); the FMCOption is only a carrier here.
static double RlmX_SettingsTab_ToSlider(int32 Lo, int32 Hi, int32 V)
{
	FMCOption O; O.Type = FMCOption::Int; O.Value = V; O.Min = Lo; O.Max = Hi;
	return MCOptionToSlider(O);
}
static int32 RlmX_SettingsTab_ValueOf(int32 Lo, int32 Hi, double Slider)
{
	FMCOption O; O.Type = FMCOption::Int; O.Min = Lo; O.Max = Hi;
	return (int32)MCOptionFromSlider(O, Slider); // already floored (MCOptionsList.cpp:93); the Java option value is an Integer (OptionInstance.java:344-350)
}

// getTranslatableFromPreference (RST:169-174): MANUAL with a region shows the region's translationKey, else the preference's.
static FMCRichText RlmX_SettingsTab_FromPref(const FMCRealmsRegionPref& P)
{
	FMCRichText T = P.Preference == 2 && P.Region ? Rlm_T(P.Region->Key)                                                                                                        // :170-171 MANUAL, region().translationKey; FMCRealmsRegionPref.h:55 "2 manual"
		: Rlm_T(P.Preference == 0 ? TEXT("realms.configuration.region_preference.automatic_player") : TEXT("realms.configuration.region_preference.automatic_owner"));          // :172 RegionSelectionPreference.java:11-12
	return Rlm_Color(T, 0xAAAAAA);                                                                                                                                              // :173 withStyle(ChatFormatting.GRAY) = 11184810, as MCRealmsScrSubscriptionTab.cpp:11
}

// getServiceQualityIcon (RST:176-185): the icon of the chosen region's quality, UNKNOWN when it has none.
static FString RlmX_SettingsTab_QualityIcon(const FMCRealmsRegionPref& P, const TArray<FMCRealmsRegionData>& Q)
{
	if (P.Region) for (const FMCRealmsRegionData& D : Q) if (D.Region == P.Region) return MCRealms_QualityIcon(D.Quality);                                                     // :179-181 containsKey, getOrDefault UNKNOWN
	return MCRealms_QualityIcon(5);                                                                                                                                            // :182-183 ServiceQuality.UNKNOWN, ServiceQuality.java:13-17
}

// ---- OptionInstanceSliderButton (OptionInstance.java:423-537): the widget RST:107-108 createButton makes from an IntRange option
// (IntRange is a SliderableValueSet, OptionInstance.java:308/323, whose default buttonFactory is the slider, :597-600 -> :207-210, height 20).
struct FRlmX_SettingsTab_Slider : FRlmSlider
{
	int32 Lo, Hi; // the IntRange of the option (RST:163)
	FRlmX_SettingsTab_Slider(int32 InLo, int32 InHi, int32 Initial, const FMCRichText& Tip)
		: FRlmSlider(212, 20, RlmX_SettingsTab_ToSlider(InLo, InHi, Initial),                                                                                                  // :443 super(..., values.toSliderValue(instance.get())); 212 from RST:107 createButton(minecraft.options, 0, 0, 212)
			[InLo, InHi](double V) { return Rlm_T(TEXT("options.chunks"), { LexToString(RlmX_SettingsTab_ValueOf(InLo, InHi, V)) }); },                                       // :452-456 updateMessage: instance.toString.apply(fromSliderValue(value)); the toString is RST:162 translatable("options.chunks", value)
			nullptr),                                                                                                                                                         // :459-473 applyValue: applyValueImmediately (IntRange default, :308-311) -> applyUnsavedValue sets the instance and fires the listener, NO_ACTION (RST:165). C++: the slider IS the value, Save() reads S.Value
		Lo(InLo), Hi(InHi)
	{ Tooltip = Tip; }                                                                                                                                                        // :455 setTooltip(tooltipSupplier.apply(...)); the supplier is the constant tooltip (RST:161 cachedConstantTooltip, :39/:41)
	// :475-482 resetValue, :484-492 delayed apply and :494-500 onRelease need no code: applyValueImmediately is always true, the instance follows the slider on every change
	// (:467-473), and the release sound is FRlmSlider::OnRelease (MCRealmsUi.cpp:152).
	virtual bool KeyPressed(const FRlmKey& K) override // :502-536, replaces AbstractSliderButton.keyPressed (:106-123), never calls it
	{
		if (K.Selection()) { S.bCanChangeValue = !S.bCanChangeValue; return true; }                                        // :504-507 toggle canChangeValue
		if (S.bCanChangeValue)
		{
			const bool bLeft = K.Vk == 1073741904, bRight = K.Vk == 1073741903;                                            // isLeft/isRight (ASB:113-114); VK codes as MCRealmsScrCodes.cpp:191
			if (bLeft || bRight)
			{
				// values.previous/next are current -/+ 1 and always present (OptionInstance.java:328-334), so the fractional fallback (:528-532) never runs
				const int32 Step = RlmX_SettingsTab_ValueOf(Lo, Hi, S.Value) + (bLeft ? -1 : 1);                           // :513 previous, :521 next
				SetValue(RlmX_SettingsTab_ToSlider(Lo, Hi, Step));                                                         // :515, :523 setValue -> clamps 0..1 (MCWidgets.cpp:131 = ASB:131), then Apply + Msg (FRlmSlider::After, MCRealmsUi.h:222)
				return true;                                                                                               // :516, :524
			}
		}
		return false;                                                                                                      // :535
	}
};

struct FRlmX_SettingsTab_Tab : FRlmConfigTab // RealmsSettingsTab extends GridLayoutTab implements RealmsConfigurationTab (RST:33)
{
	FRlmConfigureRef Configure;                                                                                                                                                // :44 configurationScreen
	FMCRealmsServerRef Server;                                                                                                                                                // :46 serverData
	TArray<FMCRealmsRegionData> Quality;                                                                                                                                       // :47 regionServiceQuality
	TSharedPtr<FRlmScrollLayout> Scroll;                                                                                                                                       // :48 scrollableLayout
	TSharedPtr<FRlmBox> NameEdit, DescEdit;                                                                                                                                   // :50-51 descEdit, nameEdit
	TSharedPtr<FRlmX_SettingsTab_Slider> RenderBtn, SimBtn;                                                                                                                    // :52-53 @Nullable renderDistanceOption, simulationDistanceOption; null when no tier
	int32 RenderMin = 0, RenderMax = 0, SimMin = 0, SimMax = 0;                                                                                                               // the IntRange of the two options (:163)
	int32 InitialRender = 0, InitialSim = 0;                                                                                                                                 // :54-55 initialRenderDistance, initialSimulationDistance; Java int fields, 0 without a tier
	TSharedPtr<FRlmString> RegionString;                                                                                                                                      // :56 selectedRegionStringWidget
	TSharedPtr<FRlmImage> RegionImage;                                                                                                                                        // :57 selectedRegionImageWidget
	FMCRealmsRegionPref Preferred;                                                                                                                                            // :58 preferredRegionSelection; the RegionSelection record (:292-293) = FMCRealmsRegionPref
	TSharedPtr<FRlmButton> CloseOpen;                                                                                                                                         // :49 closeOpenButton
	bool bNameValid = true;                                                                                                                                                   // the text colour state of the nameEdit responder (:93-101), the Java default colour is the valid one

	bool Save();                                                                                                                                                              // :255-290
	void PressCloseOpen();                                                                                                                                                   // :123-143 the closeOpenButton lambda
	bool IsRealmNameValid() const;                                                                                                                                            // :187-191
	void OpenPreferenceSelector();                                                                                                                                            // :193-201
	void ApplyRegion(const FMCRealmsRegionPref& P);                                                                                                                           // :203-206
	void UpdateRegionPreferenceValues();                                                                                                                                      // :208-212

	FRlmX_SettingsTab_Tab(FRlmConfigureRef InConfigure, FMCRealmsServerRef InServer, const FMCRealmsTier* InTier, const TArray<FMCRealmsRegionData>& InQuality)
		: Configure(MoveTemp(InConfigure)), Server(MoveTemp(InServer)), Quality(InQuality)                                                                                     // :44-47; :45 minecraft is only used for the font (:90) and options (:107-108)
	{
		if (InTier)                                                                                                                                                           // :71 tierConfiguration != null
		{
			RenderMin = InTier->Render.Min; RenderMax = InTier->Render.Max;                                                                                                   // :72 renderDistanceRange, IntRange(range.min(), range.max()) :163
			InitialRender = InTier->Render.bCurrent ? InTier->Render.Current : InTier->Render.Default;                                                                        // :73 currentOrDefault (:152-154) requireNonNullElse(current, defaultValue)
			SimMin = InTier->Simulation.Min; SimMax = InTier->Simulation.Max;                                                                                                // :77 simDistanceRange
			InitialSim = InTier->Simulation.bCurrent ? InTier->Simulation.Current : InTier->Simulation.Default;                                                               // :78
		}                                                                                                                                                                    // :82-85 else both options stay null
		TSharedRef<FRlmLinear> Content = Rlm_Column();                                                                                                                       // :87 LinearLayout.vertical()
		Content->Default.Pad(8);                                                                                                                                             // :88 defaultCellSetting().padding(8)
		Scroll = MakeShared<FRlmScrollLayout>(Content, Configure->ContentHeight());                                                                                          // :89
		Layout->Add(Scroll.ToSharedRef(), 0, 0);                                                                                                                               // :89 layout.addChild(..., 0, 0)
		NameEdit = MakeShared<FRlmBox>(212, 20, Rlm_T(TEXT("mco.configure.world.name")));                                                                                   // :91, :34
		NameEdit->SetMaxLength(32);                                                                                                                                          // :92 setMaxLength(32)
		NameEdit->B.Formatters.Add([this](const FString& Str, int32) -> FMCRichText                                                                                          // setTextColor (:95, :99): the port of the colour is a formatter, as MCWorldOptionsScreen.h:50-56
		{
			if (bNameValid) return FMCRichText();                                                                                                                            // :99 setTextColor(-2039584) = the EditBox default (MCEditBox.cpp:8), empty = try the next, fall back to it
			FMCTextRun R; R.Text = Str; R.bHasColor = true; R.Color = 0xDF5050; FMCRichText Out; Out.Add(R); return Out;                                                     // :95 setTextColor(-2142128) = 0xFFD50450, MCWorldOptionsScreen.h:49
		});
		NameEdit->Responder = [this](const FString&)                                                                                                                        // :93-101 setResponder
		{
			bNameValid = IsRealmNameValid();
			NameEdit->Tooltip = bNameValid ? FMCRichText() : Rlm_T(TEXT("mco.configure.world.name.validation.whitespace"));                                                  // :94-100, REALM_NAME_VALIDATION_ERROR_TOOLTIP (:43); empty FMCRichText = setTooltip(null)
		};
		Content->Add(RlmX_SettingsTab_Labeled(Rlm_T(TEXT("mco.configure.world.name")), NameEdit.ToSharedRef()));                                                            // :102
		DescEdit = MakeShared<FRlmBox>(212, 20, Rlm_T(TEXT("mco.configure.world.description")));                                                                            // :103
		DescEdit->SetMaxLength(32);                                                                                                                                         // :104 setMaxLength(32)
		Content->Add(RlmX_SettingsTab_Labeled(Rlm_T(TEXT("mco.configure.world.description")), DescEdit.ToSharedRef()));                                                     // :105
		if (InTier)                                                                                                                                                          // :106 both options were made together (:74, :79), so both buttons exist together
		{
			RenderBtn = MakeShared<FRlmX_SettingsTab_Slider>(RenderMin, RenderMax, InitialRender, Rlm_T(TEXT("mco.configure.world.renderDistance.tooltip")));                 // :74-76 createDistanceOption(:156-167), :107 createButton; RENDER_DISTANCE_TOOLTIP (:39)
			Content->Add(RlmX_SettingsTab_Labeled(Rlm_T(TEXT("mco.configure.world.renderDistance")), RenderBtn.ToSharedRef()));                                             // :107 RENDER_DISTANCE_LABEL (:38)
			SimBtn = MakeShared<FRlmX_SettingsTab_Slider>(SimMin, SimMax, InitialSim, Rlm_T(TEXT("mco.configure.world.simulationDistance.tooltip")));                        // :79-81, :108; SIMULATION_DISTANCE_TOOLTIP (:41)
			Content->Add(RlmX_SettingsTab_Labeled(Rlm_T(TEXT("mco.configure.world.simulationDistance")), SimBtn.ToSharedRef()));                                            // :108 SIMULATION_DISTANCE_LABEL (:40)
		}
		TSharedRef<FRlmLinear> RegionAndButton = Rlm_Column();                                                                                                               // :111 LinearLayout.vertical()
		TSharedRef<FRlmEqual> Region = RegionAndButton->Add(MakeShared<FRlmEqual>(212, 9));                                                                                 // :112
		RegionString = Region->Add(MakeShared<FRlmString>(192, 9, Rlm_Lit(TEXT(""))));                                                                                      // :113
		RegionImage = Region->Add(MakeShared<FRlmImage>(10, 8, MCRealms_QualityIcon(5), true));                                                                             // :114 ImageWidget.sprite(10, 8, ServiceQuality.UNKNOWN.getIcon())
		RegionAndButton->Add(MakeShared<FRlmButton>(Rlm_T(TEXT("mco.configure.world.buttons.region_preference")), [this] { OpenPreferenceSelector(); }, 212, 20));          // :115-119 Button.builder(...
		Content->Add(RlmX_SettingsTab_Labeled(Rlm_T(TEXT("mco.configure.world.region_preference")), RegionAndButton));                                                      // :120 REGION_PREFERENCE_LABEL (:42)
		CloseOpen = MakeShared<FRlmButton>(Rlm_Lit(TEXT("")), [this] { PressCloseOpen(); }, 212, 20);                                                                       // :121-147 Component.empty(), bounds(0, 0, 212, 20)
		FRlmCell CloseCell = Content->Default; CloseCell.PadBottom(8);                                                                                                      // :146 content.newCellSettings().paddingBottom(8)
		Content->Add(CloseOpen.ToSharedRef(), CloseCell);
		CloseOpen->bActive = false;                                                                                                                                         // :148 active = false
		UpdateData(Server);                                                                                                                                                 // :149 updateData(serverData), the constructor parameter
	}

	virtual void DoLayout(const FRlmRect& R) override // :214-219
	{
		Scroll->Arrange();                      // :216 scrollableLayout.arrangeElements()
		Scroll->SetMaxH(R.H - 2);               // :217 setMaxHeight(screenRectangle.height() - 2)
		FRlmGridTab::DoLayout(R);               // :218 super.doLayout(screenRectangle)
	}

	virtual void OnSelected(FMCRealmsServerRef S) override { UpdateData(S); }                        // :221-224
	virtual void OnDeselected(FMCRealmsServerRef) override { Save(); }                               // :250-253

	virtual void UpdateData(FMCRealmsServerRef S) override // :226-248
	{
		Server = S;                                                                                                                                                          // :228
		// :229-231 the null check fills RegionSelectionPreferenceDto.DEFAULT = AUTOMATIC_OWNER with no region (RegionSelectionPreferenceDto.java:8); the C++ parser already
		// leaves RegionPref { 1, nullptr } when the answer has none (MCRealmsClient.cpp:136), so nothing to do.
		if (Server->RegionPref.Preference == 2 && !Server->RegionPref.Region && Quality.Num() && Quality[0].Region)                                                          // :233-237 MANUAL without a region: the first key of regionServiceQuality
			Server->RegionPref.Region = Quality[0].Region;                                                                                                                   // :236 ifPresent
		CloseOpen->SetMsg(Rlm_T(Server->State == EMCRealmsState::Open ? TEXT("mco.configure.world.buttons.close") : TEXT("mco.configure.world.buttons.open")));              // :239-240
		CloseOpen->bActive = true;                                                                                                                                           // :241
		Preferred = Server->RegionPref;                                                                                                                                      // :242-244
		NameEdit->SetValue(Server->bName ? Server->Name : TEXT(""));                                                                                                         // :245 requireNonNullElse(getName(), "")
		DescEdit->SetValue(Server->Motd);                                                                                                                                    // :246 setValue(getDescription())
		UpdateRegionPreferenceValues();                                                                                                                                      // :247
	}

};

bool FRlmX_SettingsTab_Tab::IsRealmNameValid() const // :187-191
{
	const FString InName = NameEdit->Value(), Trimmed = InName.TrimStartAndEnd(); // :188-189 trim() trims the chars <= ' '; TrimStartAndEnd trims whitespace, as MCRealmsScrInvites.cpp:7
	return !Trimmed.IsEmpty() && InName.Len() == Trimmed.Len(); // :190
}

void FRlmX_SettingsTab_Tab::OpenPreferenceSelector() // :193-201
{
	Rlm_SetScreen(RlmScr_Region(Configure, [this](const FMCRealmsRegionPref& P) { ApplyRegion(P); }, Quality, Preferred)); // :194-200
}

void FRlmX_SettingsTab_Tab::ApplyRegion(const FMCRealmsRegionPref& P) // :203-206
{
	Preferred = P;                             // :204
	UpdateRegionPreferenceValues();            // :205
}

void FRlmX_SettingsTab_Tab::UpdateRegionPreferenceValues() // :208-212
{
	RegionString->SetMsg(RlmX_SettingsTab_FromPref(Preferred));               // :209 setMessage(getTranslatableFromPreference(...))
	RegionImage->Id = RlmX_SettingsTab_QualityIcon(Preferred, Quality);       // :210 updateResource(getServiceQualityIcon(...))
	RegionImage->bVisible = Preferred.Preference == 2;                        // :211 setVisible(preference == RegionSelectionPreference.MANUAL)
}

void FRlmX_SettingsTab_Tab::PressCloseOpen() // :123-143 the closeOpenButton lambda
{
	if (Server->State == EMCRealmsState::Open)                                                                                                                          // :125 serverData.state == State.OPEN
		Rlm_SetScreen(RlmPopup_Custom(Configure, Rlm_T(TEXT("mco.configure.world.close.question.title")), Rlm_T(TEXT("mco.configure.world.close.question.line1")),       // :127-131 RealmsPopups.customPopupScreen
			[this](FRlmPopup&) { if (Save()) Configure->CloseTheWorld(); }));
	else if (Save()) Configure->OpenTheWorld(false);
}

bool FRlmX_SettingsTab_Tab::Save() // :255-290
{
	const FString RealmName = NameEdit->Value().TrimStartAndEnd();                                                                                                     // :256 getValue().trim()
	const int32 RenderDistance = RenderBtn ? RlmX_SettingsTab_ValueOf(RenderMin, RenderMax, RenderBtn->S.Value) : InitialRender;                                        // :257 option.get(): the instance value tracks the slider (OptionInstance.java:467-473)
	const int32 SimDistance = SimBtn ? RlmX_SettingsTab_ValueOf(SimMin, SimMax, SimBtn->S.Value) : InitialSim;                                                         // :258
	const int32 PrevRender = InitialRender, PrevSim = InitialSim;                                                                                                      // :259-260
	const int32* UpdRender = RenderDistance == InitialRender ? nullptr : &RenderDistance;                                                                              // :261 Integer updatedRenderDistance, null when unchanged
	const int32* UpdSim = SimDistance == InitialSim ? nullptr : &SimDistance;                                                                                          // :262
	// :263-269 the regionSelectionPreference null check cannot fail here: updateData (:229-231) and the C++ default keep it set. Objects.equals(realmName, serverData.name)
	// is false while the server has no name (:61 bName), so bName is tested first.
	if (Server->bName && RealmName.Equals(Server->Name, ESearchCase::CaseSensitive) && DescEdit->Value().Equals(Server->Motd, ESearchCase::CaseSensitive)
		&& Preferred.Preference == Server->RegionPref.Preference && Preferred.Region == Server->RegionPref.Region
		&& !UpdRender && !UpdSim)
		return true;                                                                                                                                                    // :270 nothing changed
	InitialRender = RenderDistance; InitialSim = SimDistance;                                                                                                          // :273-274
	const bool bSaved = Configure->SaveSettings(RealmName, DescEdit->Value(), Preferred, UpdRender, UpdSim);                                                          // :275-283 configurationScreen.saveSettings(name, desc, preference, region, renderDistance, simulationDistance)
	if (!bSaved) { InitialRender = PrevRender; InitialSim = PrevSim; }                                                                                                 // :284-287 restore on failure
	return bSaved;                                                                                                                                                     // :289
}

FRlmConfigTabRef RlmTab_Settings(FRlmConfigureRef Configure, FMCRealmsServerRef S, const FMCRealmsTier* Tier, const TArray<FMCRealmsRegionData>& Quality)
{
	return MakeShared<FRlmX_SettingsTab_Tab>(MoveTemp(Configure), MoveTemp(S), Tier, Quality);
}