// MCDebugOptionsScreen.cpp — Q356. Citations in the header; extra here:
// label colours (DOSC:177-194): always true -2142128 = 0xFFDF5050, false -4539718 = 0xFFBABABA, overlay true -171 = 0xFF000055,
// never true -1; name colour -8355712 = 0xFF808080 when not allowed (DOSC:231); subtitle colour -2142128 (DOSC:39).
#include "Gui/MCDebugOptionsScreen.h"
#include "Gui/MCChat.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCGuiDraw.h"    // MCGui_Width for the search box, MCGui_Split for the wrapped subtitle
#include "Gui/MCTooltip.h"    // MCLang
#include "Gui/MCHud.h"        // GMCHud.bReducedDebug (Minecraft.showOnlyReducedInfo, DOSC:169)
#include "Player/MCOptions.h" // GMCOptions.Get("reducedDebugInfo")
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"

// The registry: DebugScreenEntries.bootstrap :70-125 in registration order. Category: every DebugEntryNoop is RENDERER
// (DebugEntryNoop.java:33-34), the anonymous visualize_environment_attribute subclass keeps it (:120-125 overrides only isAllowed),
// everything else is the default SCREEN_TEXT (DebugScreenEntry.java:14-15). Allowed: isAllowed(true) overrides —
// game_version (DebugEntryVersion.java:27-29), fps (:37-39), tps (:66-68), memory (:52-54), detailed_memory (:41-43),
// system_specs (:89-91), chunk_render_stats (:20-22), chunk_source_stats (:51-53), entity_render_stats (:29-31),
// player_section_position (:32-34), lightmap_texture (:29-31), sound_cache (:12-14), gpu_utilization (:28-30),
// simple_performance_impactors (:44-46)
// (DebugEntryNoop.java:10-16,28-30); the two environment attributes are !reduced && canUseRestrictedDebugFeatures
// (DebugEntryEnvironmentAttribute.java:32-34, DebugScreenEntries.java:120-125).
static const FMCMDebugEntryDef MCDebugEntryTable[] =
{
	{ TEXT("game_version"), 0, 1 },                          // DebugScreenEntries.java:70
	{ TEXT("fps"), 0, 1 },                                   // :71
	{ TEXT("tps"), 0, 1 },                                   // :72
	{ TEXT("memory"), 0, 1 },                                // :73
	{ TEXT("detailed_memory"), 0, 1 },                       // :74
	{ TEXT("system_specs"), 0, 1 },                          // :75
	{ TEXT("looking_at_block_state"), 0, 0 },                // :76
	{ TEXT("looking_at_block_tags"), 0, 0 },                 // :77
	{ TEXT("looking_at_fluid_state"), 0, 0 },                // :78
	{ TEXT("looking_at_fluid_tags"), 0, 0 },                 // :79
	{ TEXT("looking_at_entity"), 0, 0 },                     // :80
	{ TEXT("looking_at_entity_tags"), 0, 0 },                // :81
	{ TEXT("chunk_render_stats"), 0, 1 },                    // :82
	{ TEXT("chunk_generation_stats"), 0, 0 },                // :83
	{ TEXT("chunk_source_stats"), 0, 1 },                    // :84
	{ TEXT("entity_render_stats"), 0, 1 },                   // :85
	{ TEXT("particle_render_stats"), 0, 0 },                 // :86
	{ TEXT("chunk_section_status"), 0, 0 },                  // :87
	{ TEXT("chunk_load_status"), 0, 0 },                     // :88
	{ TEXT("player_position"), 0, 0 },                       // :89
	{ TEXT("player_section_position"), 0, 1 },               // :90
	{ TEXT("player_speed"), 0, 0 },                          // :91
	{ TEXT("light_levels"), 0, 0 },                          // :92
	{ TEXT("lightmap_texture"), 0, 1 },                      // :93
	{ TEXT("heightmap"), 0, 0 },                             // :94
	{ TEXT("biome"), 0, 0 },                                 // :95
	{ TEXT("local_difficulty"), 0, 0 },                      // :96
	{ TEXT("day_count"), 0, 0 },                             // :97
	{ TEXT("entity_spawn_counts"), 0, 0 },                   // :98
	{ TEXT("sound_mood"), 0, 0 },                            // :99
	{ TEXT("sound_cache"), 0, 1 },                           // :100
	{ TEXT("post_effects"), 0, 0 },                          // :101
	{ TEXT("entity_hitboxes"), 1, 0 },                       // :102 Noop -> RENDERER
	{ TEXT("chunk_borders"), 1, 0 },                         // :103
	{ TEXT("3d_crosshair"), 1, 0 },                          // :104
	{ TEXT("chunk_section_paths"), 1, 0 },                   // :105
	{ TEXT("gpu_utilization"), 0, 1 },                       // :106
	{ TEXT("simple_performance_impactors"), 0, 1 },          // :107
	{ TEXT("chunk_section_octree"), 1, 0 },                  // :108
	{ TEXT("visualize_water_levels"), 1, 0 },                // :109
	{ TEXT("visualize_heightmap"), 1, 0 },                   // :110
	{ TEXT("visualize_collision_boxes"), 1, 0 },             // :111
	{ TEXT("visualize_entity_supporting_blocks"), 1, 0 },    // :112
	{ TEXT("visualize_block_light_levels"), 1, 0 },          // :113
	{ TEXT("visualize_sky_light_levels"), 1, 0 },            // :114
	{ TEXT("visualize_solid_faces"), 1, 0 },                 // :115
	{ TEXT("visualize_chunks_on_server"), 1, 0 },            // :116
	{ TEXT("visualize_sky_light_sections"), 1, 0 },          // :117
	{ TEXT("chunk_section_visibility"), 1, 0 },              // :118
	{ TEXT("environment_attribute"), 0, 2 },                 // :119
	{ TEXT("visualize_environment_attribute"), 1, 2 },       // :120-125 anonymous Noop subclass
};

const FMCMDebugEntryDef* MCDebugEntryDefs(int32& Count)
{
	Count = (int32)(sizeof(MCDebugEntryTable) / sizeof(MCDebugEntryTable[0]));
	return MCDebugEntryTable;
}

bool MCDebugEntryAllowed(const TCHAR* Name, bool bReduced)
{
	int32 Count = 0;
	const FMCMDebugEntryDef* Table = MCDebugEntryDefs(Count);
	for (int32 I = 0; I < Count; ++I)
	{
		if (FString(Table[I].Name) != Name) continue;
		switch (Table[I].Allowed)
		{
			case 1: return true;                                  // isAllowed returns true unconditionally
			case 2: return !bReduced;                             // !reduced && canUseRestrictedDebugFeatures; P has no restricted gate (FMCDebugInput.bRestrictedFeatures defaults true)
			default: return !bReduced;                            // the interface default (DebugScreenEntry.java:10-12) and Noop(false)
		}
	}
	return !bReduced;
}

// Serialized names: DebugScreenEntryStatus.java:7-9, DebugScreenProfile.java:7-8.
static const TCHAR* MCDStatusName(int32 Status)
{
	switch (Status)
	{
		case MCDEStatusAlwaysOn: return TEXT("alwaysOn");
		case MCDEStatusInOverlay: return TEXT("inOverlay");
		default: return TEXT("never");
	}
}

static int32 MCDStatusFromName(const FString& Name)
{
	if (Name == TEXT("alwaysOn")) return MCDEStatusAlwaysOn;
	if (Name == TEXT("inOverlay")) return MCDEStatusInOverlay;
	if (Name == TEXT("never")) return MCDEStatusNever;
	return -1;
}

// DebugScreenEntries.PROFILES (:128-162): DEFAULT and PERFORMANCE, each entry -> IN_OVERLAY except fps ALWAYS_ON in PERFORMANCE.
struct FMCMDebugProfileEntry { const TCHAR* Name; int32 Status; };
static const FMCMDebugProfileEntry MCDProfileDefaultEntries[] =
{
	{ TEXT("3d_crosshair"), MCDEStatusInOverlay },                 // :130-131
	{ TEXT("game_version"), MCDEStatusInOverlay },                 // :132-133
	{ TEXT("tps"), MCDEStatusInOverlay },                          // :134-135
	{ TEXT("fps"), MCDEStatusInOverlay },                          // :136-137
	{ TEXT("memory"), MCDEStatusInOverlay },                       // :138-139
	{ TEXT("system_specs"), MCDEStatusInOverlay },                 // :140-141
	{ TEXT("player_position"), MCDEStatusInOverlay },              // :142-143
	{ TEXT("player_section_position"), MCDEStatusInOverlay },      // :144-145
	{ TEXT("simple_performance_impactors"), MCDEStatusInOverlay }, // :146-147
};
static const FMCMDebugProfileEntry MCDProfilePerformanceEntries[] =
{
	{ TEXT("tps"), MCDEStatusInOverlay },                          // :150-151
	{ TEXT("fps"), MCDEStatusAlwaysOn },                           // :152-153
	{ TEXT("gpu_utilization"), MCDEStatusInOverlay },              // :154-155
	{ TEXT("memory"), MCDEStatusInOverlay },                       // :156-157
	{ TEXT("simple_performance_impactors"), MCDEStatusInOverlay }, // :158-159
};

FMCMDebugEntryList GMCDebugEntries;

// debug-profile.json in the folder the options are saved in (FPaths::ProjectSavedDir, MCGameScreens.cpp:465; the file name
// is DebugScreenEntryList.java:43).
static FString MCDProfilePath() { return FPaths::ProjectSavedDir() / TEXT("debug-profile.json"); }

void FMCMDebugEntryList::Load()
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *MCDProfilePath()))
	{
		ResetToProfile(MCDProfileDefault); // :50-53 no file -> resetToProfile(DEFAULT), no save
		return;
	}
	// Codec (:56-67, SerializedOptions :193-204): optional "profile" string, optional "custom" map path -> status.
	// Hand-rolled scan of the same shape; anything unparseable takes the catch branch (:68-72): DEFAULT + save.
	int32 I = 0;
	auto SkipWs = [&Text, &I]() { while (I < Text.Len() && (Text[I] == TEXT(' ') || Text[I] == TEXT('\t') || Text[I] == TEXT('\r') || Text[I] == TEXT('\n'))) ++I; };
	auto ReadQuoted = [&Text, &I, &SkipWs](FString& Out) -> bool
	{
		SkipWs();
		if (I >= Text.Len() || Text[I] != TEXT('"')) return false;
		++I;
		Out.Reset();
		while (I < Text.Len() && Text[I] != TEXT('"'))
		{
			if (Text[I] == TEXT('\\') && I + 1 < Text.Len()) ++I; // escaped char, kept as-is (the codec writes none)
			Out.AppendChar(Text[I]);
			++I;
		}
		if (I >= Text.Len()) return false;
		++I; // closing quote
		return true;
	};
	SkipWs();
	if (I >= Text.Len() || Text[I] != TEXT('{')) { ResetToProfile(MCDProfileDefault); Save(); return; } // :68-72
	++I;
	bool bHaveProfile = false;
	TMap<FString, int32> Custom;
	bool bBad = false;
	for (;;)
	{
		SkipWs();
		if (I >= Text.Len()) { bBad = true; break; }
		if (Text[I] == TEXT('}')) { ++I; break; }
		if (Text[I] == TEXT(',')) { ++I; continue; }
		FString Key;
		if (!ReadQuoted(Key)) { bBad = true; break; }
		SkipWs();
		if (I >= Text.Len() || Text[I] != TEXT(':')) { bBad = true; break; }
		++I;
		if (Key == TEXT("profile"))
		{
			FString V;
			if (!ReadQuoted(V)) { bBad = true; break; }
			if (V == TEXT("default")) { Profile = MCDProfileDefault; bHaveProfile = true; }       // DebugScreenProfile.java:7
			else if (V == TEXT("performance")) { Profile = MCDProfilePerformance; bHaveProfile = true; } // :8
			else { bBad = true; break; }
		}
		else if (Key == TEXT("custom"))
		{
			SkipWs();
			if (I >= Text.Len() || Text[I] != TEXT('{')) { bBad = true; break; }
			++I;
			for (;;)
			{
				SkipWs();
				if (I >= Text.Len()) { bBad = true; break; }
				if (Text[I] == TEXT('}')) { ++I; break; }
				if (Text[I] == TEXT(',')) { ++I; continue; }
				FString EK, EV;
				if (!ReadQuoted(EK)) { bBad = true; break; }
				SkipWs();
				if (I >= Text.Len() || Text[I] != TEXT(':')) { bBad = true; break; }
				++I;
				if (!ReadQuoted(EV)) { bBad = true; break; }
				const int32 St = MCDStatusFromName(EV);
				if (St < 0) { bBad = true; break; }
				// The map codec keys are ResourceKeys (:194-195): serialized "minecraft:<path>" (DebugScreenEntries.java:65-67).
				FString Path = EK.StartsWith(TEXT("minecraft:")) ? EK.RightChop(10) : EK;
				Custom.Add(Path, St);
			}
			if (bBad) break;
		}
		else // unknown field: skip its value (quoted string, object, or scalar)
		{
			SkipWs();
			if (I < Text.Len() && Text[I] == TEXT('"')) { FString V; if (!ReadQuoted(V)) { bBad = true; break; } }
			else if (I < Text.Len() && Text[I] == TEXT('{'))
			{
				int32 Depth = 0;
				for (; I < Text.Len(); ++I) { if (Text[I] == TEXT('{')) ++Depth; else if (Text[I] == TEXT('}')) { if (--Depth == 0) break; } }
				if (I >= Text.Len()) { bBad = true; break; }
				++I;
			}
			else for (; I < Text.Len() && Text[I] != TEXT(',') && Text[I] != TEXT('}'); ++I) {}
		}
	}
	if (bBad) { ResetToProfile(MCDProfileDefault); Save(); return; } // :68-72
	if (bHaveProfile) ResetToProfile(Profile);                       // :62-63
	else { Statuses.Reset(); for (const TPair<FString, int32>& KV : Custom) Statuses.Add(KV.Key, KV.Value); Profile = -1; } // :65-66 custom map, profile null
}

void FMCMDebugEntryList::Save()
{
	// (:179-191): {"profile":"<name>"} while a profile is set, else {"custom":{...}} with the whole status map.
	FString Out;
	if (Profile >= 0) Out = FString::Printf(TEXT("{\"profile\":\"%s\"}"), Profile == MCDProfileDefault ? TEXT("default") : TEXT("performance"));
	else
	{
		Out = TEXT("{\"custom\":{");
		bool bFirst = true;
		for (const TPair<FString, int32>& KV : Statuses)
		{
			if (!bFirst) Out += TEXT(",");
			bFirst = false;
			Out += FString::Printf(TEXT("\"minecraft:%s\":\"%s\""), *KV.Key, MCDStatusName(KV.Value));
		}
		Out += TEXT("}}");
	}
	FFileHelper::SaveStringToFile(Out, *MCDProfilePath()); // :185-187 writeStringToFile, UTF-8
}

void FMCMDebugEntryList::ResetToProfile(int32 P)
{
	Profile = P;                       // :83
	Statuses.Reset();                  // resetStatuses (:77-80)
	const FMCMDebugProfileEntry* Entries = P == MCDProfilePerformance ? MCDProfilePerformanceEntries : MCDProfileDefaultEntries;
	const int32 Count = P == MCDProfilePerformance ? (int32)(sizeof(MCDProfilePerformanceEntries) / sizeof(MCDProfilePerformanceEntries[0]))
		: (int32)(sizeof(MCDProfileDefaultEntries) / sizeof(MCDProfileDefaultEntries[0]));
	for (int32 I = 0; I < Count; ++I) Statuses.Add(Entries[I].Name, Entries[I].Status); // PROFILES.get (:84)
}

void FMCMDebugEntryList::LoadProfile(int32 P)
{
	ResetToProfile(P); // :88; rebuildCurrentList (:89) has no P-side state — MCDebug_Lines gates by status at draw time
}

bool FMCMDebugEntryList::AnyAlwaysOn() const
{
	static bool bLoaded = false; if (!bLoaded) { bLoaded = true; GMCDebugEntries.Load(); } // the constructor reads the file (:45); asked every frame, so before any use
	for (const TPair<FString, int32>& KV : Statuses) if (KV.Value == MCDEStatusAlwaysOn) return true;
	return false;
}

int32 FMCMDebugEntryList::GetStatus(const FString& Name) const
{
	const int32* S = Statuses.Find(Name);
	return S ? *S : MCDEStatusNever; // :92-94 getOrDefault NEVER
}

static FAutoConsoleCommand MCTestF3EntryCmd(TEXT("mc.test.f3entry"), TEXT("mc.test.f3entry NAME 0|1|2 - always, with F3, never"), FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& A) { if (A.Num() == 2) GMCDebugEntries.SetStatus(A[0], FCString::Atoi(*A[1])); }));

void FMCMDebugEntryList::SetStatus(const FString& Name, int32 Status)
{
	Profile = -1;                  // :101 profile = null (custom)
	Statuses.Add(Name, Status);    // :102 put
	// rebuildCurrentList (:103) has no P-side state — MCDebug_Lines gates by status at draw time
	Save();                        // :104
}

bool FMCMDebugEntryList::IsEnabledByStatus(const FString& Name) const
{
	const int32 S = GetStatus(Name);
	// rebuildCurrentList (:160): ALWAYS_ON, or IN_OVERLAY while the overlay is visible. NEVER (and absent) is hidden.
	return (S == MCDEStatusAlwaysOn || (S == MCDEStatusInOverlay && GMCF3Open)) && MCDebugEntryAllowed(*Name, GMCHud.bReducedDebug || GMCOptions.Get(TEXT("reducedDebugInfo")) != 0.0); // isAllowed (:162)
}

// ---- the screen (DOSC) ----

FMCMDebugOptionsScreen GMCDebugOptionsScreen;

void FMCMDebugOptionsScreen::Open()
{
	bOpen = true;                 // KeyboardHandler.java:267
	Search.Value.Reset();         // a fresh EditBox (:62)
	Search.Cursor = Search.Highlight = Search.DisplayPos = 0;
	Search.bFocused = true;       // setInitialFocus(searchBox) (:87-89)
	Search.bCanChangeValue = true;
	Search.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; // font.width
	Search.Hint = MCLang(TEXT("debug.options.search")); // setHint(SEARCH) (:64)
	ScrollAmount = 0;
	bScrolling = false;
	UpdateSearch();
}

void FMCMDebugOptionsScreen::UpdateSearch()
{
	Rows.Reset();
	Filter = Search.Value; // :293 the raw value; contains (:299) is case-sensitive
	int32 Count = 0;
	const FMCMDebugEntryDef* Table = MCDebugEntryDefs(Count);
	// COMPARATOR (:261-265): category sortKey (SCREEN_TEXT 1.0 < RENDERER 2.0, DebugEntryCategory.java:7-12), then the
	// identifier (all "minecraft:<path>", DebugScreenEntries.java:65-67, so the path decides).
	TArray<int32> Idx;
	for (int32 I = 0; I < Count; ++I) Idx.Add(I);
	Idx.Sort([&Table](int32 A, int32 B)
	{
		if (Table[A].Category != Table[B].Category) return Table[A].Category < Table[B].Category;
		return FString(Table[A].Name) < FString(Table[B].Name);
	});
	int32 LastCat = -1;
	for (int32 K = 0; K < Idx.Num(); ++K)
	{
		const FMCMDebugEntryDef& E = Table[Idx[K]];
		// :299 isAllowed(false) && path.contains(value) — with reduced false every entry is allowed (the env attributes
		// need canUseRestrictedDebugFeatures, which P defaults true).
		if (!MCDebugEntryAllowed(E.Name, false)) continue;
		if (!Filter.IsEmpty() && !FString(E.Name).Contains(Filter)) continue;
		if (E.Category != LastCat) // :300-305 a category header on every change
		{
			Rows.Add(-1 - (int32)E.Category);
			LastCat = E.Category;
		}
		Rows.Add(Idx[K]);
	}
	ContentRows = Rows.Num() * 20; // ITEM_HEIGHT (:266)
	// notifyListUpdated -> refreshScrollAmount (:310,314): clamp to the new max.
	ScrollAmount = FMath::Clamp(ScrollAmount, 0.0, (double)FMath::Max(0, ContentRows - ListH()));
}

int32 FMCMDebugOptionsScreen::ScrollerHeight() const
{
	// resizingScrollbar (AbstractScrollArea.java:99-113): clamp((int)((float)(h*h)/contentH), 32, max(h-8, 32)); (int) truncates.
	if (ListH() <= 0) return 32;
	return FMath::Clamp((int32)((float)(ListH() * ListH()) / (float)FMath::Max(1, ContentRows)), 32, FMath::Max(ListH() - 8, 32));
}

int32 FMCMDebugOptionsScreen::ScrollBarY() const
{
	// (:109-113)
	if (MaxScroll() == 0) return ListTop();
	return FMath::Max(ListTop(), (int32)(ScrollAmount * (double)(ListH() - ScrollerHeight()) / (double)MaxScroll()) + ListTop());
}

void FMCMDebugOptionsScreen::SetScrollAmount(double NewAmount)
{
	ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)MaxScroll()); // clampScrollAmount (:66-68)
}

void FMCMDebugOptionsScreen::Draw(FMCGuiList& L, int32 ScreenW, int32 ScreenH, int32 Mx, int32 My, double NowMs)
{
	GuiW = ScreenW;
	GuiH = ScreenH; SetScrollAmount(ScrollAmount); // refreshScrollAmount
	// extractBlurredBackground (:81-84): the debug overlay keeps drawing behind, then blur + menu background.
	L.MenuBackground(GuiW, GuiH, true);

	// Header (DOSC:56-67): a vertical LinearLayout (spacing 8) centred in the 61-high header (HeaderAndFooterLayout.java:33),
	// holding the centred title row (spacing 8: spacer 350/3 = 116, StringWidget TITLE, EditBox 116x20) and the wrapped
	// SUBTITLE (maxWidth 350, centered, colour -2142128).
	const FMCRichText TitleT = MCPlainText(MCLang(TEXT("debug.options.title"))); // :38, :61
	const int32 TitleW = L.WidthOf(TitleT);
	FMCRichText WarnT = MCPlainText(MCLang(TEXT("debug.options.warning")));      // :39
	if (WarnT.Num()) { WarnT[0].bHasColor = true; WarnT[0].Color = 0xDF5050; }    // withColor(-2142128) (:39)
	TArray<FMCRichText> WarnLines;
	MCGui_Split(WarnT, 350, WarnLines);                                           // MultiLineLabel.create(font, message, 350) (:67)
	const int32 RowW = 116 + 8 + TitleW + 8 + 116;                                // :59-65, spacer 350/3 (:60)
	int32 WarnMaxW = 0;                                                            // the label width is the widest wrapped line (:47-49)
	for (const FMCRichText& WL : WarnLines) WarnMaxW = FMath::Max(WarnMaxW, L.WidthOf(WL));
	const int32 VW = FMath::Max(RowW, WarnMaxW);                                   // the vertical layout is as wide as its widest child
	const int32 TotalH = 20 + 8 + WarnLines.Num() * 9;                            // row height 20 (EditBox :62) + spacing 8 (:56) + lines * 9 (MultiLineTextWidget.java:53)
	const int32 StartY = (61 - TotalH) / 2;                                       // centred in the header (HeaderAndFooterLayout.java:33)
	const int32 StartX = (GuiW - VW) / 2;
	const int32 RowX = StartX + (VW - RowW) / 2;                                  // the title row is centred (:66)
	// Title StringWidget: height 9, vertically centred in the 20-high row (:61 alignVerticallyMiddle).
	L.String(TitleT, RowX + 116 + 8, StartY + (20 - 9) / 2, -1);
	// Search EditBox 116x20 (:62), hint SEARCH (:64).
	Search.X = RowX + 116 + 8 + TitleW + 8;
	Search.Y = StartY;
	Search.W = 116;
	Search.H = 20;
	Search.Draw(L, NowMs);
	// SUBTITLE (:67): each wrapped line centred, lineHeight 9 (MultiLineTextWidget.java:61-64).
	for (int32 LI = 0; LI < WarnLines.Num(); ++LI)
		L.Centered(WarnLines[LI], StartX + VW / 2, StartY + 20 + 8 + LI * 9, -1);

	// The option list (ContainerObjectSelectionList, :260-317): the 350-wide column centred (getRowWidth :285-287),
	// clipped between the header 61 and the footer 33 (:45).
	const int32 CX = ContentX();
	L.Clip(CX, ListTop(), CX + 350, GuiH - 33);
	const bool bReduced = GMCHud.bReducedDebug || GMCOptions.Get(TEXT("reducedDebugInfo")) != 0.0; // showOnlyReducedInfo (:169)
	TArray<FMCButton> Tips; // the not-allowed tooltips draw over every widget after the unclip (MCWidgets.h:55)
	for (int32 R = 0; R < Rows.Num(); ++R)
	{
		const int32 RowY = RowTop(R);
		if (RowY + 20 <= ListTop() || RowY >= GuiH - 33) continue; // outside the clipped area
		if (Rows[R] < 0) // CategoryEntry (:124-154): the centred bold+underlined label, vertically centred in the row (:135-139)
		{
			const int32 Cat = -1 - Rows[R];
			FMCRichText CatT = MCPlainText(MCLang(Cat == 0 ? TEXT("debug.options.category.text") : TEXT("debug.options.category.renderer")));
			if (CatT.Num()) { CatT[0].bBold = true; CatT[0].bUnderlined = true; } // DebugEntryCategory.java:8,11
			L.Centered(CatT, CX + 175, RowY + (20 - 9) / 2, -1);
			continue;
		}
		int32 Count = 0;
		const FMCMDebugEntryDef* Table = MCDebugEntryDefs(Count);
		const FMCMDebugEntryDef& E = Table[Rows[R]];
		const bool bAllowed = MCDebugEntryAllowed(E.Name, bReduced); // :169 entry.isAllowed(showOnlyReducedInfo)
		// The name (DOSC:170-175,231): the path, italic + grey -8355712 when not allowed, at (contentX, contentY + 5).
		FMCRichText NameT = MCPlainText(FString(E.Name));
		if (NameT.Num()) { if (!bAllowed) { NameT[0].bItalic = true; NameT[0].bHasColor = true; NameT[0].Color = 0x808080; } }
		L.String(NameT, CX, RowY + 5, bAllowed ? -1 : -8355712);
		// The three CycleButtons (:177-194,232-242): 60x16 at the row top, right-aligned; never, overlay, always in that order.
		const int32 Status = GMCDebugEntries.GetStatus(E.Name);
		const int32 ButtonsStartX = CX + 350 - 180; // :232 contentX + contentWidth - 3 * 60
		const int32 BX[3] = { ButtonsStartX, ButtonsStartX + 60, ButtonsStartX + 120 }; // never, overlay, always (:237-239)
		const int32 Cur[3] = { MCDEStatusNever, MCDEStatusInOverlay, MCDEStatusAlwaysOn };
		for (int32 B = 0; B < 3; ++B)
		{
			const bool bValue = Status == Cur[B]; // :251-253 setValue(status == ...)
			FMCButton Btn;
			Btn.X = BX[B]; Btn.Y = RowY; Btn.W = 60; Btn.H = 16; // :182,240-242
			Btn.bActive = !bValue; // :254-256 active = !getValue()
			FMCRichText Lab = MCPlainText(MCLang(B == 2 ? TEXT("debug.entry.always") : (B == 1 ? TEXT("debug.entry.overlay") : TEXT("options.off")))); // :40-42
			if (Lab.Num())
			{
				// :177-194 withColor: always true -2142128, overlay true -171, never true -1, false -4539718.
				Lab[0].bHasColor = true;
				Lab[0].Color = bValue ? (B == 2 ? 0xDF5050 : (B == 1 ? 0x000055 : 0xFFFFFF)) : 0xBABABA;
			}
			Btn.Text = Lab;
			Btn.Id = 93000 + R * 3 + B;
			Btn.Draw(L, Mx, My, NowMs);
		}
		// :233-235 the not-allowed tooltip while the row is hovered left of the buttons.
		const bool bRowHov = Mx >= CX && My >= RowY && Mx < CX + 350 && My < RowY + 20;
		if (!bAllowed && bRowHov && Mx < ButtonsStartX)
		{
			FMCButton Tip;
			Tip.X = CX; Tip.Y = RowY; Tip.W = ButtonsStartX - CX; Tip.H = 20;
			Tip.Id = 93500 + R;
			Tip.TooltipKey = TEXT("debug.options.notAllowed.tooltip"); // :43
			Tips.Add(Tip);
		}
	}
	L.Unclip();

	// Scroll bar (AbstractScrollArea.java:136-140,149; width 6), like MCSocialScreen.cpp:252-258.
	if (MaxScroll() > 0)
	{
		const int32 SBX = CX + 350 - 6;
		L.Sprite(TEXT("widget/scroller_background"), SBX, ListTop(), 6, ListH());
		L.Sprite(TEXT("widget/scroller"), SBX, ScrollBarY(), 6, ScrollerHeight());
	}

	// Footer (:69-75): a horizontal LinearLayout (spacing 4) centred in the 33-high footer (HeaderAndFooterLayout.java:34,111-114):
	// the two profile buttons (width 120, :102) and Done (width 60, :75). The guiScale button (:72-74) is not in the card's list.
	const int32 FooterW = 120 + 4 + 120 + 4 + 60;
	const int32 FX = (GuiW - FooterW) / 2;
	const int32 FY = GuiH - 33 + (33 - 20) / 2; // the 20-high buttons centred in the footer (align 0.5/0.5)
	FMCButton DefaultBtn, PerfBtn, DoneBtn;
	DefaultBtn.X = FX; DefaultBtn.Y = FY; DefaultBtn.W = 120; DefaultBtn.H = 20;
	DefaultBtn.Text = MCPlainText(MCLang(TEXT("debug.options.profile.default"))); // :92 translationKey (DebugScreenProfile.java:7)
	DefaultBtn.bActive = !GMCDebugEntries.IsUsingProfile(MCDProfileDefault);      // :103 active = !isUsingProfile
	DefaultBtn.Id = 93600;
	PerfBtn.X = FX + 124; PerfBtn.Y = FY; PerfBtn.W = 120; PerfBtn.H = 20;
	PerfBtn.Text = MCPlainText(MCLang(TEXT("debug.options.profile.performance"))); // :92 (DebugScreenProfile.java:8)
	PerfBtn.bActive = !GMCDebugEntries.IsUsingProfile(MCDProfilePerformance);       // :103
	PerfBtn.Id = 93601;
	DoneBtn.X = FX + 248; DoneBtn.Y = FY; DoneBtn.W = 60; DoneBtn.H = 20;
	DoneBtn.Text = MCPlainText(MCLang(TEXT("gui.done"))); // :75 CommonComponents.GUI_DONE
	DoneBtn.Id = 93602;
	DefaultBtn.Draw(L, Mx, My, NowMs);
	PerfBtn.Draw(L, Mx, My, NowMs);
	DoneBtn.Draw(L, Mx, My, NowMs);

	for (const FMCButton& Tip : Tips) MCWidgetTooltip(L, Tip, Mx, My, NowMs, GuiW, GuiH);
}

bool FMCMDebugOptionsScreen::Click(double Mx, double My, int32 Button)
{
	if (!bOpen) return false;
	// Search box (EditBox.java:406-413): focus + cursor move; a click elsewhere drops the focus. The responder
	// (DOSC:63) refires on every value change.
	if (Mx >= Search.X && My >= Search.Y && Mx < Search.X + Search.W && My < Search.Y + Search.H)
	{
		Search.bFocused = true;
		Search.bCanChangeValue = true; // :407
		Search.Click(Mx, false);
		UpdateSearch();
		return true;
	}
	Search.bFocused = false;
	// Footer (:69-75), same geometry as Draw.
	const int32 FooterW = 120 + 4 + 120 + 4 + 60;
	const int32 FX = (GuiW - FooterW) / 2;
	const int32 FY = GuiH - 33 + (33 - 20) / 2;
	if (Button == 0)
	{
		if (Mx >= FX && My >= FY && Mx < FX + 120 && My < FY + 20)
		{
			if (GMCDebugEntries.IsUsingProfile(MCDProfileDefault)) return true; // inactive (:103)
			MCUi_Mark(); GMCDebugEntries.LoadProfile(MCDProfileDefault); // :93 loadProfile
			GMCDebugEntries.Save();                        // :94 save; the buttons' active state is computed from IsUsingProfile at draw time (:97-103)
			return true;
		}
		if (Mx >= FX + 124 && My >= FY && Mx < FX + 244 && My < FY + 20)
		{
			if (GMCDebugEntries.IsUsingProfile(MCDProfilePerformance)) return true;
			MCUi_Mark(); GMCDebugEntries.LoadProfile(MCDProfilePerformance); // :93
			GMCDebugEntries.Save();                             // :94
			return true;
		}
		if (Mx >= FX + 248 && My >= FY && Mx < FX + 308 && My < FY + 20)
		{
			MCUi_Mark(); bOpen = false; // :75 Done -> onClose
			return true;
		}
		// The option rows' three status buttons (:232-242). An inactive button takes no click (AbstractWidget.java:122-125
		// isActive gate; active = !value, :254-256), so clicking the current status does nothing.
		const int32 CX = ContentX();
		int32 Count = 0;
		const FMCMDebugEntryDef* Table = MCDebugEntryDefs(Count);
		for (int32 R = 0; R < Rows.Num(); ++R)
		{
			const int32 RowY = RowTop(R);
			if (Rows[R] < 0) continue; // category rows have no buttons (:124-154)
			if (My < ListTop() || My >= ListTop() + ListH()) break; // a row under the title or the buttons takes no clicks
			if (Mx < CX || My < RowY || Mx >= CX + 350 || My >= RowY + 16) continue;
			const int32 ButtonsStartX = CX + 170; // :232
			const int32 Cur[3] = { MCDEStatusNever, MCDEStatusInOverlay, MCDEStatusAlwaysOn };
			const int32 Status = GMCDebugEntries.GetStatus(Table[Rows[R]].Name);
			for (int32 B = 0; B < 3; ++B)
			{
				const int32 BX = ButtonsStartX + B * 60; // never, overlay, always (:237-239)
				if (Mx < BX || Mx >= BX + 60) continue;
				if (Status == Cur[B]) continue; // the button is inactive for the current value (:254-256)
				MCUi_Mark(); GMCDebugEntries.SetStatus(Table[Rows[R]].Name, Cur[B]); // :182,188,194 -> setValue (:207-215)
				return true;
			}
		}
	}
	// Scroll bar grab (AbstractScrollArea.java:70-77), only while scrollable.
	// (bar at contentX + 350 - 6 .. + 350, same grab box as MCSocialScreen.cpp:352-361)
	bScrolling = MaxScroll() > 0 && Mx >= ContentX() + 344 && Mx <= ContentX() + 350 && My >= ListTop() && My < ListTop() + ListH();
	return true;
}

void FMCMDebugOptionsScreen::Wheel(double ScrollY)
{
	if (!MCGui_MouseIn(0, ListTop(), GuiW, ListTop() + ListH())) return; // the wheel turns the list only while the mouse is over it (ContainerEventHandler.java:79-81)
	// mouseScrolled (AbstractScrollArea.java:28-35): scrollAmount - scrollY * scrollRate, the rate 10
	// (ScrollableLayout.java:34 defaultSettings(10)); the scrollable() gate is maxScrollAmount > 0 (:87-89).
	if (MaxScroll() > 0) SetScrollAmount(ScrollAmount - ScrollY * 10.0);
}

void FMCMDebugOptionsScreen::Drag(int32 Mx, int32 My, double dY)
{
	// mouseDragged while the bar is grabbed (AbstractScrollArea.java:38-55), same as MCSocialScreen.cpp:348-361.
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

bool FMCMDebugOptionsScreen::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip)
{
	if (!bOpen) return false;
	if (Vk == 256) { bOpen = false; return true; } // ESC: the default Screen.keyPressed closes (Screen.java:134-165); the screen adds no key handling
	if (Search.bFocused) // the focused EditBox takes the keys (EditBox.java:285-357); the responder refires (:63)
	{
		Search.Key(Vk, bShift, bCtrl, Clip); // isCopy/isCut write the selection into Clip (:331-341), isPaste inserts it (:334-339)
		UpdateSearch();
		return true;
	}
	return false;
}

void FMCMDebugOptionsScreen::Char(TCHAR C)
{
	// charTyped goes to the focused widget (EditBox.java:369-383); the responder updates the list (:63).
	if (!Search.bFocused) return;
	Search.Char(C);
	UpdateSearch();
}