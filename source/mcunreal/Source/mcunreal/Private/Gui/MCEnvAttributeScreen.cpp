// MCEnvAttributeScreen.cpp — Q393-f3. The screen layout cites are in the header; extra cites here:
// selection rendering (AbstractSelectionList.java:357-377): the selected entry is outlined white (-1) while the
// list is focused, else grey (-8355712); the hovered entry is outlined grey; the selection fill is outlined by
// filling the rect then filling the inside inset by 1 with -16777216 (extractSelection :370-377). Entry text at
// contentX + 5, contentY + 2, colour -1, clipped to contentWidth - 10 (DEAOSS:170-177).
#include "Gui/MCEnvAttributeScreen.h"
#include "Gui/MCWidgets.h"      // FMCButton, MCWidgetTooltip
#include "Gui/MCGuiDraw.h"      // MCGui_Width (the search box width lambda, as MCDebugOptionsScreen.cpp:407 pattern)
#include "Gui/MCTooltip.h"      // MCLang (the Done label, DEAOSS:71 CommonComponents.GUI_DONE)
#include "World/MCEnvironment.h" // FMCEnvironment::Get — the actuation setters, DimensionType, HasSkyLight
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FString GMCEnvAttrSelected; // DebugEntryEnvironmentAttribute.java:21 (static, null = empty)

// The registry, EnvironmentAttributes.java:19-183 in registration order; register() gives every id the
// "minecraft:" namespace (Identifier.withDefaultNamespace, :186-190), and the list shows the full identifiers
// (DEAOSS:134-140).
static const TCHAR* const GMCEnvAttributeIdTable[] =
{
	TEXT("visual/fog_color"),                       // :19
	TEXT("visual/fog_start_distance"),              // :22
	TEXT("visual/fog_end_distance"),                // :25
	TEXT("visual/sky_fog_end_distance"),            // :29
	TEXT("visual/cloud_fog_end_distance"),          // :33
	TEXT("visual/water_fog_color"),                 // :37
	TEXT("visual/water_fog_start_distance"),        // :41
	TEXT("visual/water_fog_end_distance"),          // :44
	TEXT("visual/sky_color"),                       // :48
	TEXT("visual/sunrise_sunset_color"),            // :51
	TEXT("visual/cloud_color"),                     // :55
	TEXT("visual/cloud_height"),                    // :58
	TEXT("visual/sun_angle"),                       // :61
	TEXT("visual/moon_angle"),                      // :64
	TEXT("visual/star_angle"),                      // :67
	TEXT("visual/moon_phase"),                      // :70
	TEXT("visual/star_brightness"),                 // :73
	TEXT("visual/has_sky_occluder"),                // :77
	TEXT("visual/block_light_tint"),                // :80
	TEXT("visual/sky_light_color"),                 // :84
	TEXT("visual/sky_light_factor"),                // :87
	TEXT("visual/night_vision_color"),              // :91
	TEXT("visual/ambient_light_color"),             // :95
	TEXT("visual/default_dripstone_particle"),      // :99
	TEXT("visual/ambient_particles"),               // :102
	TEXT("audio/background_music"),                 // :105
	TEXT("audio/music_volume"),                     // :108
	TEXT("audio/ambient_sounds"),                   // :111
	TEXT("audio/firefly_bush_sounds"),              // :114
	TEXT("gameplay/sky_light_level"),               // :117
	TEXT("gameplay/can_start_raid"),                // :121
	TEXT("gameplay/water_evaporates"),              // :122
	TEXT("gameplay/bed_rule"),                      // :125
	TEXT("gameplay/straw_bed_rule"),                // :128
	TEXT("gameplay/respawn_anchor_works"),          // :131
	TEXT("gameplay/nether_portal_spawns_piglin"),   // :134
	TEXT("gameplay/fast_lava"),                     // :137
	TEXT("gameplay/increased_fire_burnout"),        // :140
	TEXT("gameplay/eyeblossom_open"),               // :143
	TEXT("gameplay/turtle_egg_hatch_chance"),       // :146
	TEXT("gameplay/piglins_zombify"),               // :149
	TEXT("gameplay/snow_golem_melts"),              // :152
	TEXT("gameplay/creaking_active"),               // :155
	TEXT("gameplay/surface_slime_spawn_chance"),    // :158
	TEXT("gameplay/cat_waking_up_gift_chance"),     // :161
	TEXT("gameplay/bees_stay_in_hive"),             // :164
	TEXT("gameplay/monsters_burn"),                 // :167
	TEXT("gameplay/can_pillager_patrol_spawn"),     // :168
	TEXT("gameplay/natural_mob_spawns"),            // :171
	TEXT("gameplay/creature_world_gen_spawn_probability"), // :174
	TEXT("gameplay/villager_activity"),             // :178
	TEXT("gameplay/baby_villager_activity"),        // :181
};

const TCHAR* MCEnvAttrTypeName(const FString& Id)
{
	static const TMap<FString, const TCHAR*> Other = { { TEXT("villager_activity"), TEXT("activity") }, { TEXT("baby_villager_activity"), TEXT("activity") }, { TEXT("ambient_particles"), TEXT("ambient_particles") }, { TEXT("ambient_sounds"), TEXT("ambient_sounds") }, { TEXT("background_music"), TEXT("background_music") }, { TEXT("bed_rule"), TEXT("bed_rule") }, { TEXT("straw_bed_rule"), TEXT("bed_rule") }, { TEXT("natural_mob_spawns"), TEXT("mob_spawn_settings") }, { TEXT("moon_phase"), TEXT("moon_phase") }, { TEXT("default_dripstone_particle"), TEXT("particle") }, { TEXT("eyeblossom_open"), TEXT("tri_state") }, { TEXT("cloud_color"), TEXT("argb_color") }, { TEXT("sunrise_sunset_color"), TEXT("argb_color") }, { TEXT("block_light_tint"), TEXT("rgb_color") } };
	int32 At = INDEX_NONE; const FString N = Id.FindLastChar(TEXT('/'), At) ? Id.Mid(At + 1) : Id; if (const TCHAR* const* O = Other.Find(N)) return *O; if (N.EndsWith(TEXT("_color"))) return TEXT("rgb_color"); if (N.EndsWith(TEXT("_angle"))) return TEXT("angle_degrees");
	for (const TCHAR* F : { TEXT("_distance"), TEXT("_height"), TEXT("_factor"), TEXT("_brightness"), TEXT("_volume"), TEXT("_chance"), TEXT("_probability"), TEXT("_level") }) if (N.EndsWith(F)) return TEXT("float"); return TEXT("boolean");
}
int32 MCEnvAttrShape(const FString& Id) { const FString T = MCEnvAttrTypeName(Id); return T == TEXT("boolean") ? 0 : T == TEXT("float") || T == TEXT("angle_degrees") ? 1 : T == TEXT("rgb_color") ? 3 : T == TEXT("argb_color") ? 4 : 2; }

const TCHAR* const* MCEnvAttributeIds(int32& Count)
{
	Count = UE_ARRAY_COUNT(GMCEnvAttributeIdTable);
	return GMCEnvAttributeIdTable;
}

// Component.translatable(key, args): each %s takes the next arg in order (MCLangArgs verbatim, MCCommandParse.cpp:13-23);
// the layer toggle's "options.generic_value" label (CycleButton.java:61-63 -> AbstractCycleButton.java:122-124).
static FString GMCEnv_LangArgs(const TCHAR* Key, const TArray<FString>& Args)
{
	FString S = MCLang(Key);
	for (const FString& A : Args)
	{
		const int32 I = S.Find(TEXT("%s"), ESearchCase::CaseSensitive);
		if (I == INDEX_NONE) break;
		S = S.Left(I) + A + S.RightChop(I + 2);
	}
	return S;
}

const TCHAR* MCEnvLayerKindName(uint8 Kind)
{
	// EnvironmentAttributeSystem.java:167-176 kindName; the weather and flash layers are both Time-based (:172).
	switch (Kind)
	{
	case 1: return TEXT("Biome");
	case 2: return TEXT("Timeline");
	case 3:
	case 4: return TEXT("Time-based");
	default: return TEXT("Constant");
	}
}

// The weather attribute set: the union of the RAIN and THUNDER keys (WeatherAttributes.java:13-37).
bool MCEnvIsWeatherAttr(const FString& AttrId)
{
	static const TSet<FString> S = {
		TEXT("minecraft:visual/sky_color"), TEXT("minecraft:visual/fog_color"), TEXT("minecraft:visual/cloud_color"),
		TEXT("minecraft:gameplay/sky_light_level"), TEXT("minecraft:visual/sky_light_color"), TEXT("minecraft:visual/sky_light_factor"),
		TEXT("minecraft:visual/star_brightness"), TEXT("minecraft:visual/sunrise_sunset_color"), TEXT("minecraft:gameplay/bees_stay_in_hive") };
	return S.Contains(AttrId);
}

void MCEnvBuildLayers(const FString& AttrId, TArray<FMCMCEnvLayerDef>& OutLayers)
{
	OutLayers.Reset();
	// The same data FMCEnvironment::Load reads (MCEnvironment.cpp:62-115): dimension_types.<id>.attributes /
	// .timelines, timelines.<id>.tracks.<attrId>, biomes.<id>.attributes.
	FString Text;
	TSharedPtr<FJsonObject> Root;
	const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcenv.json"); // :65
	if (!FFileHelper::LoadFileToString(Text, *Path)) return;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()) return;

	const FString DimId = FMCEnvironment::Get().DimensionType(); // the current dimension (MCEnvironment.h:40)
	int32 Index = 0; // the layerIndex counter, assigned in the order the layers are added (EnvironmentAttributeSystem.java:372-391)
	const TSharedPtr<FJsonObject>* DimTypes = nullptr;
	const TSharedPtr<FJsonObject>* Dim = nullptr;
	if (Root->TryGetObjectField(TEXT("dimension_types"), DimTypes)
		&& (*DimTypes)->TryGetObjectField(DimId, Dim) && Dim->IsValid())
	{
		// 1. the dimension Constant layer: addConstantLayer(dimensionType.attributes()) (EnvironmentAttributeSystem.java:79-81).
		const TSharedPtr<FJsonObject>* Attrs = nullptr;
		if ((*Dim)->TryGetObjectField(TEXT("attributes"), Attrs) && (*Attrs)->HasField(AttrId))
			OutLayers.Add({ Index++, 0 });
		// 2. the Biome layer when any biome provides the attribute (:83-88), added after the dimension one (:67-68).
		bool bBiome = false;
		const TSharedPtr<FJsonObject>* Biomes = nullptr;
		if (Root->TryGetObjectField(TEXT("biomes"), Biomes))
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : (*Biomes)->Values)
			{
				const TSharedPtr<FJsonObject>* BAttrs = nullptr;
				if (KV.Value->AsObject()->TryGetObjectField(TEXT("attributes"), BAttrs) && (*BAttrs)->HasField(AttrId))
				{ bBiome = true; break; }
			}
		}
		if (bBiome) OutLayers.Add({ Index++, 1 });
		// 3. one Timeline layer per dimension timeline having a track for the attribute (:71-77, :253-265).
		TArray<FString> DimTimelines;
		(*Dim)->TryGetStringArrayField(TEXT("timelines"), DimTimelines);
		const TSharedPtr<FJsonObject>* TLRoot = nullptr;
		if (Root->TryGetObjectField(TEXT("timelines"), TLRoot))
		{
			for (const FString& TId : DimTimelines)
			{
				const TSharedPtr<FJsonObject>* TL = nullptr;
				if (!(*TLRoot)->TryGetObjectField(TId, TL) || !TL->IsValid()) continue;
				const TSharedPtr<FJsonObject>* Tracks = nullptr;
				if ((*TL)->TryGetObjectField(TEXT("tracks"), Tracks) && (*Tracks)->HasField(AttrId))
					OutLayers.Add({ Index++, 2 });
			}
		}
		// 4. the weather Time-based layer: one per weather attribute when the level can have weather
		// (EnvironmentAttributeSystem.java:74-76; WeatherAttributes.java:39-65). P's stand-in for
		// level.canHaveWeather() is FMCEnvironment's Eval weather gate (MCEnvironment.cpp:203-205): skylight overworld.
		if (MCEnvIsWeatherAttr(AttrId) && FMCEnvironment::Get().HasSkyLight() && DimId == TEXT("minecraft:overworld"))
			OutLayers.Add({ Index++, 3 });
	}
	// 5. the flash Time-based layers for sky_color and sky_light_factor, added last (ClientLevel.java:272-279:
	// addDefaultLayers :273 then the two flashes gated getSkyFlashTime() > 0).
	if (AttrId == TEXT("minecraft:visual/sky_color") || AttrId == TEXT("minecraft:visual/sky_light_factor"))
		OutLayers.Add({ Index++, 4 });
}

// ValueSampler.disabledLayers (EnvironmentAttributeSystem.java:287): per attribute, the disabled layer indices.
// setLayerDisabled (:318-331): add (:323-325) or remove (:326-327), then invalidateTickCache (:330);
// isDisabled (:333-335) is the lookup.
static TMap<FString, TSet<int32>> GMCEnvDisabledLayers;

bool MCEnvLayerIsDisabled(const FString& AttrId, int32 LayerIndex)
{
	const TSet<int32>* S = GMCEnvDisabledLayers.Find(AttrId);
	return S && S->Contains(LayerIndex);
}

void MCEnvSetLayerDisabled(const FString& AttrId, int32 LayerIndex, bool bDisabled)
{
	TSet<int32>& S = GMCEnvDisabledLayers.FindOrAdd(AttrId);
	if (bDisabled) S.Add(LayerIndex);   // :323-325
	else S.Remove(LayerIndex);          // :326-327
}

bool MCEnvAnyLayerDisabled(const FString& AttrId) { const TSet<int32>* S = GMCEnvDisabledLayers.Find(AttrId); return S && S->Num() > 0; } // acts in FMCEnvironment::Eval

FMCMCEnvAttributeScreen GMCEnvAttributeScreen;

void FMCMCEnvAttributeScreen::Open()
{
	bOpen = true;             // KeyboardHandler.java:277
	Tab = 0;                  // init: selectTab(0, false) (:73)
	Search.Value.Reset();     // a fresh EditBox (:190)
	Search.Cursor = Search.Highlight = Search.DisplayPos = 0;
	Search.bFocused = true;   // the search box is the Attributes tab's first widget and takes the initial focus (:196)
	Search.bCanChangeValue = true;
	Search.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); };
	Search.Hint = FString(TEXT("Search")); // SEARCH_HINT (:39) — a literal string, not a translation key
	ScrollAmount = 0;
	bScrolling = bListFocused = false;
	OtherScroll = 0;
	UpdateSearch();           // filterEntries("") (:121); the selection is the entry equal to GMCEnvAttrSelected (:122-123)
}

void FMCMCEnvAttributeScreen::UpdateSearch()
{
	Rows.Reset();
	Filter = Search.Value; // filterEntries (:131)
	Rows.Add(FString(TEXT("(none)"))); // NONE (:40) is always the first entry (:133)
	// The registry entries, named by their full identifier (:134-140), filtered by matches (:141 -> :108-110:
	// the filter empty, or the lowercased name contains the lowercased filter) and sorted by name (:142).
	TArray<FString> Names;
	const FString F = Filter.ToLower();
	for (const TCHAR* const Id : GMCEnvAttributeIdTable)
	{
		const FString Name = FString(TEXT("minecraft:")) + Id;
		if (!F.IsEmpty() && !Name.ToLower().Contains(F)) continue;
		Names.Add(Name);
	}
	Names.Sort([](const FString& A, const FString& B) { return A < B; }); // :142 sorted by name
	for (const FString& N : Names) Rows.Add(N);
	ContentRows = Rows.Num() * 15 + 4; // contentHeight adds 4 (AbstractSelectionList.java:194-202); // ITEM_HEIGHT (:43, the list's itemHeight :119)
	// refreshScrollAmount (:145).
	ScrollAmount = FMath::Clamp(ScrollAmount, 0.0, (double)FMath::Max(0, ContentRows - ListH()));
}

void FMCMCEnvAttributeScreen::RefreshLayers()
{
	Layers.Reset();
	// refreshEntries (:225-242): with a selected attribute, its layers with layerIndex >= 0 (the -1
	// "Base value" entry, EnvironmentAttributeSystem.java:370, is not one, :234); none selected -> empty (:228).
	if (!GMCEnvAttrSelected.IsEmpty()) MCEnvBuildLayers(GMCEnvAttrSelected, Layers);
	ContentRows = Layers.Num() * 25 + 4; // LAYER_ITEM_HEIGHT (:44, :216)
	// refreshScrollAmount (:241).
	ScrollAmount = FMath::Clamp(ScrollAmount, 0.0, (double)FMath::Max(0, ContentRows - ListH()));
}

int32 FMCMCEnvAttributeScreen::ScrollerHeight() const
{
	// resizingScrollbar (AbstractScrollArea.java:99-113), as MCDebugOptionsScreen.cpp:361-366.
	if (ListH() <= 0) return 32;
	return FMath::Clamp((int32)((float)(ListH() * ListH()) / (float)FMath::Max(1, ContentRows)), 32, FMath::Max(ListH() - 8, 32));
}

int32 FMCMCEnvAttributeScreen::ScrollBarY() const
{
	// (:109-113), as MCDebugOptionsScreen.cpp:368-373.
	if (MaxScroll() == 0) return ListTop();
	return FMath::Max(ListTop(), (int32)(ScrollAmount * (double)(ListH() - ScrollerHeight()) / (double)MaxScroll()) + ListTop());
}

void FMCMCEnvAttributeScreen::SetScrollAmount(double NewAmount)
{
	ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)MaxScroll()); // clampScrollAmount (:66-68)
}

void FMCMCEnvAttributeScreen::Draw(FMCGuiList& L, int32 ScreenW, int32 ScreenH, int32 Mx, int32 My, double NowMs)
{
	GuiW = ScreenW;
	GuiH = ScreenH; SetScrollAmount(ScrollAmount); // refreshScrollAmount
	// extractBlurredBackground (:78-81): the debug overlay keeps drawing behind, then blur + menu background.
	L.MenuBackground(GuiW, GuiH, true);
	// TITLE (:36) is narration only (StringWidget inside the MenuTabBar header draws no visible text of its own here).

	const int32 RW = RowWidth(); // min(width - 20, 310) (:98-100)
	const int32 CX = ContentX();

	// MenuTabBar (:65-70), drawn as FMCStatsScreen::Draw draws its three: separators beside the tabs (MenuTabBar.java:39-46), then the tabs.
	const int32 TX = TabX(), TW = TabWidth();
	L.Texture(TEXT("textures/gui/header_separator.png"), 0, 22, 0, 0, TX, 2, 32, 2);
	L.Texture(TEXT("textures/gui/header_separator.png"), TX + 2 * TW, 22, 0, 0, GuiW, 2, 32, 2);
	static const TCHAR* const TabNames[2] = { TEXT("Attributes"), TEXT("Layers") }; // :37-38
	for (int32 I = 0; I < 2; ++I)
	{
		const int32 X = TX + I * TW;
		const bool bSel = Tab == I, bHi = Mx >= X && My >= 0 && Mx < X + TW && My < 24;
		L.Sprite(MCWidgetSprite(bSel, bHi, TEXT("widget/tab_selected"), TEXT("widget/tab"), TEXT("widget/tab_selected_highlighted"), TEXT("widget/tab_highlighted")), X, 0, TW, 24);
		const FMCRichText Label = MCPlainText(FString(TabNames[I]));
		if (bSel)
		{
			L.Texture(TEXT("textures/gui/menu_background.png"), X + 2, 2, 0, 0, TW - 4, 22, 32, 32); // MenuTabBar.java:100-102
			const int32 UlW = FMath::Min(L.WidthOf(Label), TW - 4), Left = X + (TW - UlW) / 2; // extractFocusUnderline :121-126
			L.Fill(Left, 22, Left + UlW, 23, -1);
		}
		MCScrollingLabel(L, Label, (X + 1 + X + TW - 1) / 2, X + 1, X + TW - 1, bSel ? 0 : 3, 24, NowMs); // extractLabel :113-119
	}
	// The Attributes tab's search box: rowWidth x 15 at (contentX, header bottom + 3) (:190, :201-203).
	if (Tab == 0)
	{
		Search.X = CX;
		Search.Y = HeaderH();
		Search.W = RW; // search.setWidth(rowWidth) (:202)
		Search.H = 15; // SEARCH_BOX_HEIGHT (:42, :190)
		Search.Draw(L, NowMs);
	}

	const int32 LT = ListTop();
	const int32 LH = ListH();
	L.Texture(TEXT("textures/gui/inworld_menu_list_background.png"), 0, LT, GuiW, LT + LH + (int32)ScrollAmount, GuiW, LH, 32, 32); // extractListBackground (AbstractSelectionList.java:229-243), the list is as wide as the screen
	// the selection outline is white while the list is focused (AbstractSelectionList.java:357-368)
	L.Clip(0, LT, GuiW, LT + LH);

	if (Tab == 0)
	{
		// The attribute entries (:133-146): the selection drawn first (extractSelection :370-377), then the text.
		for (int32 R = 0; R < Rows.Num(); ++R)
		{
			const int32 RowY = RowTop(R);
			if (RowY + 15 <= LT || RowY >= LT + LH) continue; // outside the clipped area
			const bool bSelected = (Rows[R] == FString(TEXT("(none)")) && GMCEnvAttrSelected.IsEmpty())
				|| (!Rows[R].IsEmpty() && Rows[R] == GMCEnvAttrSelected); // the entry equal to the attribute (:122-123)
			const bool bHover = Mx >= CX && My >= RowY && Mx < CX + RW && My < RowY + 15 && My >= LT && My < LT + LH;
			if (bSelected)
			{
				// :357-368 the outline colour, then the fill inset by 1 (:370-377).
				L.Fill(CX, RowY, CX + RW, RowY + 15, bListFocused ? -1 : -8355712);
				L.Fill(CX + 1, RowY + 1, CX + RW - 1, RowY + 14, -16777216);
			}
			else if (bHover)
			{
				L.Fill(CX, RowY, CX + RW, RowY + 15, -8355712);
				L.Fill(CX + 1, RowY + 1, CX + RW - 1, RowY + 14, -16777216);
			}
			// The text at contentX + 5, contentY + 2, colour -1, clipped to contentWidth - 10 (:170-177).
			// clip (:102-106): width <= max ? text : plainSubstrByWidth(text, maxWidth - font.width("...")) + "...".
			FMCRichText RowT = MCPlainText(Rows[R]);
			const int32 MaxW = RW - 14; // getContentWidth() - 10 = width - 4 - 10
			if (RowT.Num() && L.WidthOf(RowT) > MaxW)
			{
				const FString Ellipsis = TEXT("..."); // CommonComponents' ELLIPSIS
				const int32 CutW = FMath::Max(0, MaxW - L.WidthOf(MCPlainText(Ellipsis)));
				RowT = MCGui_Head(RowT, CutW);
				RowT.Append(MCPlainText(Ellipsis));
			}
			L.String(RowT, CX + 7, RowY + 4, -1); // getContentX() + 5, getContentY() + 2
		}
	}
	else
	{
		// The layer entries (:225-258): a rowWidth x 20 on/off CycleButton per layer. The label is
		// "options.generic_value" = "<index>. <kind>: On/Off": CycleButton.onOffBuilder (CycleButton.java:88-91)
		// with valueStringifier options.on/options.off (CommonComponents.java:8-9), DisplayState.NAME_AND_VALUE
		// (:96) -> createFullName (AbstractCycleButton.java:122-124) = optionNameValue(name, value) =
		// translatable("options.generic_value", name, value) (CommonComponents.java:62-64), name = literal
		// layerIndex + ". " + kind (DEAOSS:251-252). extractContents (CycleButton.java:47-58): the default
		// button sprite and default label colour — no custom colour.
		if (!GMCEnvAttrSelected.IsEmpty())
		{
			for (int32 R = 0; R < Layers.Num(); ++R)
			{
				const int32 RowY = RowTop(R);
				if (RowY + 25 <= LT || RowY >= LT + LH) continue; // outside the clipped area
				const bool bEnabled = !MCEnvLayerIsDisabled(GMCEnvAttrSelected, Layers[R].Index); // :248 !layer.disabled()
				FMCButton Toggle;
				Toggle.X = CX + 2; Toggle.Y = RowY + 2; Toggle.W = RW - 4; Toggle.H = 20; // extractContent: getContentWidth() at the content corner; // create(0, 0, 310, 20) (:248-249)
				Toggle.bActive = true;
				Toggle.Text = MCPlainText(GMCEnv_LangArgs(TEXT("options.generic_value"), {
					FString::Printf(TEXT("%d. %s"), Layers[R].Index, MCEnvLayerKindName(Layers[R].Kind)), // :251-252
					MCLang(bEnabled ? TEXT("options.on") : TEXT("options.off")) })); // CycleButton.java:88-91
				Toggle.Id = 94100 + R;
				Toggle.Draw(L, Mx, My, NowMs);
			}
		}
	}
	L.Unclip();
	L.Texture(TEXT("textures/gui/inworld_header_separator.png"), 0, LT - 2, 0, 0, GuiW, 2, 32, 2); // Screen.extractListSeparators (:512-519)
	L.Texture(TEXT("textures/gui/inworld_footer_separator.png"), 0, LT + LH, 0, 0, GuiW, 2, 32, 2);

	// Scroll bar (AbstractScrollArea.java:136-140,149; width 6), like MCDebugOptionsScreen.cpp:477-483.
	if (MaxScroll() > 0)
	{
		const int32 SBX = CX + RW + 8; // scrollBarX: getRowRight() + scrollbarWidth() + 2 (:292-294)
		L.Sprite(TEXT("widget/scroller_background"), SBX, LT, 6, LH);
		L.Sprite(TEXT("widget/scroller"), SBX, ScrollBarY(), 6, ScrollerHeight());
	}

	// The footer (:71): the Done button, Button.builder default width 150 (Button.java:12-15), centred in the
	// 33-high footer, 20 high — as MCDebugOptionsScreen.cpp:485-504.
	const int32 DoneW = 150;
	const int32 FX = (GuiW - DoneW) / 2;
	const int32 FY = GuiH - 33 + (33 - 20) / 2;
	FMCButton DoneBtn;
	DoneBtn.X = FX; DoneBtn.Y = FY; DoneBtn.W = DoneW; DoneBtn.H = 20;
	DoneBtn.Text = MCPlainText(MCLang(TEXT("gui.done"))); // :71 CommonComponents.GUI_DONE
	DoneBtn.Id = 94200;
	DoneBtn.Draw(L, Mx, My, NowMs);
}

void FMCMCEnvAttributeScreen::SelectTab(int32 NewTab)
{
	if (NewTab == Tab) return;
	Swap(ScrollAmount, OtherScroll); // each tab has its own list
	Tab = NewTab; bScrolling = false; Search.bFocused = bListFocused = false;
	if (Tab == 0) UpdateSearch(); else RefreshLayers();
}

bool FMCMCEnvAttributeScreen::Click(double Mx, double My, int32 Button)
{
	if (!bOpen) return false;
	// The search box (Attributes tab, :190): focus + cursor; a click elsewhere drops the focus. The responder
	// (:194) refires filterEntries on every value change.
	if (Tab == 0 && Mx >= Search.X && My >= Search.Y && Mx < Search.X + Search.W && My < Search.Y + Search.H)
	{
		Search.bFocused = true;
		Search.bCanChangeValue = true; // EditBox.java:406-413
		Search.Click(Mx, false);
		UpdateSearch();
		return true;
	}
	Search.bFocused = bListFocused = false;
	if (Button != 0) return true;
	const int32 RW = RowWidth();
	const int32 CX = ContentX();
	// The tab buttons (the header, :65-70): selecting a tab re-lays out; the Layers tab refreshes its entries
	// (LayersTab.doLayout :286-291).
	if (My >= 0 && My < 24 && Mx >= TabX() && Mx < TabX() + 2 * TabWidth()) { const int32 Was = Tab; SelectTab(Mx < TabX() + TabWidth() ? 0 : 1); if (Tab != Was) MCUi_Mark(); return true; }
	// The footer Done button (:71): onClose (:59-61) -> setScreen(parent) (KeyboardHandler.java:274-275 routes it).
	const int32 DoneW = 150;
	const int32 FX = (GuiW - DoneW) / 2;
	const int32 FY = GuiH - 33 + (33 - 20) / 2;
	if (Mx >= FX && My >= FY && Mx < FX + DoneW && My < FY + 20)
	{
		MCUi_Mark(); bOpen = false;
		return true;
	}
	// The list rows.
	if (Tab == 0)
	{
		for (int32 R = 0; R < Rows.Num(); ++R)
		{
			const int32 RowY = RowTop(R);
			if (Mx < CX || My < RowY || Mx >= CX + RW || My >= RowY + 15 || My < ListTop() || My >= ListTop() + ListH()) continue;
			// mouseClicked selects the entry (:180-184); setSelected writes the static attribute (:148-153),
			// null for the "(none)" entry (:133).
			bListFocused = true;
			if (Rows[R] == FString(TEXT("(none)"))) GMCEnvAttrSelected.Reset();
			else GMCEnvAttrSelected = Rows[R];
			return true;
		}
	}
	else
	{
		if (GMCEnvAttrSelected.IsEmpty()) return true; // :228 no attribute -> no entries
		for (int32 R = 0; R < Layers.Num(); ++R)
		{
			const int32 RowY = RowTop(R);
			if (Mx < CX + 2 || My < RowY + 2 || Mx >= CX + RW - 2 || My >= RowY + 22 || My < ListTop() || My >= ListTop() + ListH()) continue; // the toggle is rowWidth x 20 (:248-258, :263)
			// The on/off cycle toggles: setLayerDisabled(level, attribute, layerIndex, !enabled) (:255-257).
			MCUi_Mark(); MCEnvSetLayerDisabled(GMCEnvAttrSelected, Layers[R].Index, !MCEnvLayerIsDisabled(GMCEnvAttrSelected, Layers[R].Index));
			return true;
		}
	}
	// Scroll bar grab (AbstractScrollArea.java:70-77), only while scrollable.
	bScrolling = MaxScroll() > 0 && Mx >= CX + RW + 8 && Mx <= CX + RW + 14 && My >= ListTop() && My < ListTop() + ListH();
	return true;
}

void FMCMCEnvAttributeScreen::Wheel(double ScrollY)
{
	if (!MCGui_MouseIn(0, ListTop(), GuiW, ListTop() + ListH())) return; // the wheel turns the list only while the mouse is over it (ContainerEventHandler.java:79-81)
	// mouseScrolled (AbstractScrollArea.java:28-35): scrollAmount - scrollY * scrollRate, the rate 10
	// (ScrollableLayout.java:34 defaultSettings(10)); the scrollable() gate is maxScrollAmount > 0 (:87-89).
	if (MaxScroll() > 0) SetScrollAmount(ScrollAmount - ScrollY * 10.0);
}

void FMCMCEnvAttributeScreen::Drag(int32 Mx, int32 My, double dY)
{
	// mouseDragged while the bar is grabbed (AbstractScrollArea.java:38-55), as MCDebugOptionsScreen.cpp:582-594.
	if (!bScrolling) return;
	if (My < ListTop()) SetScrollAmount(0.0);                                 // :40-41
	else if (My >= ListTop() + ListH()) SetScrollAmount((double)MaxScroll()); // :42-43
	else
	{
		const double Max = (double)FMath::Max(1, MaxScroll());                // :45
		const double YDragScale = Max / (double)FMath::Max(1, ListH() - ScrollerHeight()); // :46-47
		SetScrollAmount(ScrollAmount + dY * YDragScale);                      // :48
	}
}

bool FMCMCEnvAttributeScreen::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip)
{
	if (!bOpen) return false;
	if (bCtrl && Vk >= 48 && Vk <= 57) { SelectTab(FMath::Clamp((Vk - 48 + 9) % 10, 0, 1)); return true; } // tabBar.keyPressed first (:94-96; TabNavigationBar.java:228-255)
	if (bCtrl && Vk == 9) { SelectTab(1 - Tab); return true; } // two tabs: forward and back are the same
	if (Vk == 256) { bOpen = false; return true; } // ESC closes: Screen.keyPressed -> onClose (:59-61)
	if (Tab == 0 && Search.bFocused) // the focused EditBox takes the keys (EditBox.java:285-357); the responder refires (:194)
	{
		Search.Key(Vk, bShift, bCtrl, Clip); // isCopy/isCut write the selection into Clip (:331-341), isPaste inserts it (:334-339)
		UpdateSearch();
		return true;
	}
	return false;
}

void FMCMCEnvAttributeScreen::Char(TCHAR C)
{
	// charTyped goes to the focused widget (EditBox.java:369-383); the responder updates the list (:194).
	if (Tab != 0 || !Search.bFocused) return;
	Search.Char(C);
	UpdateSearch();
}