// Q165: SelectWorldScreen.java + WorldSelectionList.java.
#include "Gui/MCWorldListScreen.h"
#include "Net/MCProtocol.h"
#include "Gui/MCGuiDraw.h" // MCGui_Split = Font.split (WorldSelectionList.java:520 splits the tooltips at 175)
#include "Net/MCBuffer.h" // FNbtTag, FMCNbt_ReadTag
#include "zlib.h" // direct gzip inflate for level.dat: FCompression has no size-returning gzip Decompress, and appUncompressMemoryGZIP (Compression.cpp:306-311) requires the exact uncompressed size passed in

// Q198: true while the bundled server runs — the Edit/Delete/Recreate footer buttons are then inactive (card Q198); set and defined in Gui/MCMainMenu.cpp.
extern bool GMCMenuBundledRunning;

// ChatFormatting colours via TextColor.java:26-34: RED 16733525, GOLD 16755200, YELLOW 16777045; -65536 withColor = 0xFF0000 (LevelSummary.java:167).
static const int32 MCRedRGB = 0xFF5555, MCGoldRGB = 0xFFAA00, MCYellowRGB = 0xFFFF55, MCHardcoreRGB = 0xFF0000;
// The current version is a stable release (client 26.4): SharedConstants.getCurrentVersion().stable() gates UPGRADE_TO_SNAPSHOT (LevelSummary.java:126; WorldSelectionList.java:543).
static const bool MCCurrentStable = true;

// requiresManualConversion = levelDataVersion != 19133 (LevelStorageSource.java:325).
static bool MCRequiresManualConversion(const FMCWorldListScreen::FEntry& E) { return E.DataVersion != 19133; }
// requiresFileFixing: worldVersionToFileFixerVersion (v < 4772 ? 0 : v) < latestFileFixerVersion = the last fileFixerUpper.addSchema (FileFixerUpper.java:67-73,485-490; DataFixers.java:1574).
static bool MCRequiresFileFixing(int32 V) { return (V < 4772 ? 0 : V) < 4899; }
// isCompatible: DataVersion.isCompatible = series equal (DataVersion.java; the current series is "main", LevelVersion.java:35).
static bool MCIsCompatible(const FMCWorldListScreen::FEntry& E) { return E.Series == TEXT("main"); }
// isDisabled (LevelSummary.java:137-139); corrupted and symlink override it to false (:268-270, :322-324).
static bool MCIsDisabled(const FMCWorldListScreen::FEntry& E)
{
	if (E.Kind != FMCWorldListScreen::EKind::Normal) return false;
	return !E.bLocked && !MCRequiresManualConversion(E) ? !MCIsCompatible(E) : true;
}
// backupStatus (LevelSummary.java:120-131): levelVersionNumber = Data.Version.Id, current = 5136.
enum { MCBS_NONE, MCBS_DOWNGRADE, MCBS_UPGRADE_SNAPSHOT, MCBS_FILE_FIXING };
static int32 MCBackupStatus(const FMCWorldListScreen::FEntry& E)
{
	if (MCRequiresFileFixing(E.MinecraftVersionId)) return MCBS_FILE_FIXING;             // :124-125
	if (!MCCurrentStable && E.MinecraftVersionId < MC264::DataVersion) return MCBS_UPGRADE_SNAPSHOT;    // :126-127, never on a release
	return E.MinecraftVersionId > MC264::DataVersion ? MCBS_DOWNGRADE : MCBS_NONE;                      // :129
}
static bool MCShouldBackup(const FMCWorldListScreen::FEntry& E) { return MCBackupStatus(E) != MCBS_NONE; } // :112-114; BackupStatus.shouldBackup (:229-231)
static bool MCIsDowngrade(const FMCWorldListScreen::FEntry& E) { return MCBackupStatus(E) == MCBS_DOWNGRADE; } // :116-118
// getLevelName: levelName empty -> levelId (LevelSummary.java:54-56); corrupted and symlink return the levelId (:253-255, :306-308).
static FString MCEntryName(const FMCWorldListScreen::FEntry& E) { return E.Name.IsEmpty() ? E.Folder : E.Name; }
// getWorldVersionName: name null/empty -> selectWorld.versionUnknown (LevelSummary.java:102-106).
static FString MCVersionName(const FMCWorldListScreen::FEntry& E) { return E.VersionName.IsEmpty() ? MCLang(TEXT("selectWorld.versionUnknown")) : E.VersionName; }
// primaryActionMessage (:189-191); corrupted -> recover_world.button (:273-275), symlink -> symlink_warning.more_info (:327-329).
static FMCRichText MCPrimaryActionMessage(const FMCWorldListScreen::FEntry& E)
{
	if (E.Kind == FMCWorldListScreen::EKind::Corrupted) return MCPlainText(MCLang(TEXT("recover_world.button")));
	if (E.Kind == FMCWorldListScreen::EKind::Symlink) return MCPlainText(MCLang(TEXT("symlink_warning.more_info")));
	return MCPlainText(MCLang(MCRequiresFileFixing(E.SavedVersion) ? TEXT("selectWorld.upgrade_and_play") : TEXT("selectWorld.select")));
}
// primaryActionActive = !isDisabled (:193-195); canInteract the same for SINGLEPLAYER (:605-607).
static bool MCPrimaryActionActive(const FMCWorldListScreen::FEntry& E) { return !MCIsDisabled(E); }
// canEdit / canRecreate (:201-207); corrupted and symlink override both to false (:288-295, :342-349).
static bool MCCanEdit(const FMCWorldListScreen::FEntry& E)
{
	if (E.Kind != FMCWorldListScreen::EKind::Normal) return false;
	return !MCIsDisabled(E) && !MCRequiresFileFixing(E.SavedVersion);
}
// idAndLastPlayedText (WorldSelectionList.java:427-435): levelId + " (" + short date + ")" only when lastPlayed != -1.
static FString MCIdAndDate(const FMCWorldListScreen::FEntry& E)
{
	if (E.LastPlayedMs == -1) return E.Folder; // :429 lastPlayed != -1L
	// DATE_FORMAT = DateTimeFormatter.ofLocalizedDateTime(SHORT) (Util.java:516-518): date and time as the system locale writes them, in the system time zone
	static const FCulturePtr& Sys = *new FCulturePtr(FInternationalization::Get().GetCulture(FPlatformMisc::GetDefaultLocale())); // never destroyed: at the end of the program the engine frees its cultures first
	return FString::Printf(TEXT("%s (%s)"), *E.Folder, *FText::AsDateTime(FDateTime::FromUnixTimestamp(E.LastPlayedMs / 1000), EDateTimeStyle::Short, EDateTimeStyle::Short, FString(), Sys).ToString());
}
// setTooltipForNextFrame(font.split(component, 175), mouseX, mouseY) (:520,525,530): the coloured text split at 175px.
static void MCPushSplitTooltip(const FString& Text, int32 RGB, TArray<FMCRichText>& Tooltip)
{
	FMCRichText T = MCPlainText(Text);
	if (T.Num()) { T[0].bHasColor = true; T[0].Color = RGB; }
	TArray<FMCRichText> Lines;
	MCGui_Split(T, 175, Lines);
	for (const FMCRichText& Ln : Lines) Tooltip.Add(Ln);
}
// LevelSummary.createInfo (LevelSummary.java:153-187), wrapped by mergeStyles with the -8355712 base colour (WorldSelectionList.java:441): uncoloured runs take the -8355712 op colour.
static FMCRichText MCWorldInfo(const FMCWorldListScreen::FEntry& E)
{
	FMCRichText R;
	auto Add = [&R](const FString& S, int32 RGB, bool bItalic = false)
	{
		FMCTextRun T; T.Text = S;
		T.bHasColor = true; T.Color = RGB != -1 ? RGB : 0x808080; // -1 = no explicit colour -> the mergeStyles(-8355712 = 0xFF808080) base (WorldListEntry.java:441)
		T.bItalic = bItalic;
		R.Add(T);
	};
	if (E.Kind == FMCWorldListScreen::EKind::Corrupted) { Add(MCLang(TEXT("recover_world.warning")), MCHardcoreRGB); return R; } // :243 withColor(-65536)
	if (E.Kind == FMCWorldListScreen::EKind::Symlink) { Add(MCLang(TEXT("symlink_warning.title")), MCHardcoreRGB); return R; }  // :300 withColor(-65536)
	if (E.bLocked) { Add(MCLang(TEXT("selectWorld.locked")), MCRedRGB); return R; }                                            // :154-155 RED
	if (MCRequiresManualConversion(E)) { Add(MCLang(TEXT("selectWorld.conversion")), MCRedRGB); return R; }                    // :158-159 RED
	if (!MCIsCompatible(E))
	{
		Add(MCLang(TEXT("selectWorld.incompatible.info")).Replace(TEXT("%s"), *MCVersionName(E)), MCRedRGB);                   // :162-163 RED, "Incompatible version: %s"
		return R;
	}
	if (E.bHardcore) Add(MCLang(TEXT("gameMode.hardcore")), MCHardcoreRGB);                                                   // :166-167 withColor(-65536)
	else Add(MCLang(*FString::Printf(TEXT("gameMode.%s"), *E.GameMode.ToLower())), -1);                                       // :168 translatable("gameMode." + getName())
	if (E.bCheats) { Add(TEXT(", "), -1); Add(MCLang(TEXT("selectWorld.commands")), -1); }                                    // :169-171
	if (E.bExperimental) { Add(TEXT(", "), -1); Add(MCLang(TEXT("selectWorld.experimental")), MCYellowRGB); }                 // :173-175 YELLOW
	Add(TEXT(", "), -1); Add(MCLang(TEXT("selectWorld.version")), -1); Add(TEXT(" "), -1);                                    // :177-178 literal(", ") + version + SPACE
	const bool bBackup = MCShouldBackup(E);
	if (bBackup) Add(MCVersionName(E), MCIsDowngrade(E) ? MCRedRGB : -1, !MCIsDowngrade(E));                                  // :179-183 withStyle(isDowngrade ? RED : ITALIC)
	else Add(MCVersionName(E), -1);                                                                                           // :182
	return R;
}

// The footer GridLayout (SelectWorldScreen.java:80-104): columnSpacing 8, rowSpacing 4, rowHelper(4), play and create span 2 columns at the default 150 width, the rest 71.
// Columns of 71 give a 308 wide grid centred in the footer frame (align 0.5/0.5, HeaderAndFooterLayout.java:34): x offsets 0/79/158/237, rows at GuiH-52 and GuiH-28 (60 - 44)/2 = 8 down.
void FMCWorldListScreen::FooterButtons(TArray<FMCButton>& Out) const
{
	const int32 GridX = (GuiW - 308) / 2, Row1Y = GuiH - 52, Row2Y = GuiH - 28;
	const FEntry* Sel = Worlds.IsValidIndex(Selected) ? &Worlds[Selected] : nullptr; // getSelectedOpt (WorldSelectionList.java:258-261)
	// updateButtonStatus (SelectWorldScreen.java:147-172): null summary -> play message PLAY_WORLD and everything inactive.
	const bool bFixing = Sel != nullptr && Sel->Kind == EKind::Normal && MCRequiresFileFixing(Sel->SavedVersion); // :161 requiresFileFixing
	const bool bEditOk = Sel != nullptr && MCCanEdit(*Sel) && !GMCMenuBundledRunning; // Q198 card: Edit/Recreate inactive while the bundled server runs (no such gate in Java)
	const bool bDeleteOk = Sel != nullptr && !GMCMenuBundledRunning;                  // Q198 card: Delete inactive while the bundled server runs
	Out.Reset();
	FMCButton B;
	B.Text = Sel ? MCPrimaryActionMessage(*Sel) : MCPlainText(MCLang(TEXT("selectWorld.select"))); // :84 PLAY_WORLD initial, :150,:156 primaryActionMessage
	B.X = GridX; B.Y = Row1Y; B.W = 150; B.H = 20;                                                  // span 2 at :84
	B.bActive = Sel ? MCPrimaryActionActive(*Sel) : false;                                          // :151,:157
	B.TooltipKey = bFixing ? TEXT("selectWorld.requiresFileFixingTooltip.play") : TEXT("");          // :163
	Out.Add(B);
	B.Text = MCPlainText(MCLang(TEXT("selectWorld.create"))); B.X = GridX + 158; B.W = 150; B.bActive = true; B.TooltipKey = TEXT(""); Out.Add(B); // :85-87, always active
	B.Text = MCPlainText(MCLang(TEXT("selectWorld.edit"))); B.X = GridX; B.Y = Row2Y; B.W = 71;                                             // :88-92
	B.bActive = bEditOk;                                                                                                                     // :158
	B.TooltipKey = bFixing ? TEXT("selectWorld.requiresFileFixingTooltip.edit") : TEXT("");                                                 // :162
	Out.Add(B);
	B.Text = MCPlainText(MCLang(TEXT("selectWorld.delete"))); B.X = GridX + 79; B.W = 71;                                                   // :93-97
	B.bActive = bDeleteOk;                                                                                                                  // :154,:160 canDelete is always true (:209-211)
	B.TooltipKey = TEXT(""); Out.Add(B);
	B.Text = MCPlainText(MCLang(TEXT("selectWorld.recreate"))); B.X = GridX + 158; B.W = 71;                                                // :98-102
	B.bActive = bEditOk;                                                                                                                     // :159 canRecreate = canEdit (:205-207)
	B.TooltipKey = bFixing ? TEXT("selectWorld.requiresFileFixingTooltip.recreate") : TEXT("");                                              // :164
	Out.Add(B);
	B.Text = MCPlainText(MCLang(TEXT("gui.back"))); B.X = GridX + 237; B.W = 71; B.bActive = true; B.TooltipKey = TEXT(""); Out.Add(B);      // :103 GUI_BACK
}

// fillLevels (WorldSelectionList.java:212-231) via updateFilter (:188-194): refilter AllWorlds, keep the selection by levelId.
void FMCWorldListScreen::Refilter()
{
	Filter = SearchBox.Value;
	const FString Low = Filter.ToLower(); // :218 filter.toLowerCase(Locale.ROOT)
	FString SelFolder;
	if (Worlds.IsValidIndex(Selected)) SelFolder = Worlds[Selected].Folder;
	Worlds.Reset();
	for (const FEntry& E : AllWorlds)
	{
		const FString NameLow = MCEntryName(E).ToLower(), FolderLow = E.Folder.ToLower();
		if (NameLow.Contains(Low) || FolderLow.Contains(Low)) Worlds.Add(E); // filterAccepts (:233-235)
	}
	Selected = -1;
	for (int32 I = 0; I < Worlds.Num(); ++I) if (Worlds[I].Folder == SelFolder) { Selected = I; break; } // :216-229 reselect by levelId
	ScrollToSelected();
	SetScrollAmount(ScrollAmount); // refreshScrollAmount (:237-240)
}

// scrollToEntry (AbstractSelectionList.java:254-264): scroll up when the top is above getY + 2, down when the bottom is below getBottom - 2.
void FMCWorldListScreen::ScrollToSelected()
{
	if (!Worlds.IsValidIndex(Selected)) return;
	const int32 Row = Selected + (bLoading ? 1 : 0); // the LoadingHeader takes row 0 while it is shown (WorldSelectionList.java:128)
	const int32 Top = RowTop(Row);
	const int32 TopDelta = Top - ListY() - 2;
	if (TopDelta < 0) SetScrollAmount(ScrollAmount + TopDelta);
	const int32 BottomDelta = ListBottom() - RowTop(Row) - 36 - 2; // after the first scroll
	if (BottomDelta < 0) SetScrollAmount(ScrollAmount - BottomDelta);
}

void FMCWorldListScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	LastMx = Mx;
	LastMy = My;
	Tooltip.Reset();
	SyncSearchBox();
	const int32 Bottom = ListBottom();
	// Title StringWidget "selectWorld.title" (SelectWorldScreen.java:41,49): the header vertical layout (9 + 4 + 20 = 33 high) is centred in the 49px header, so the title sits at y = (49 - 33)/2 = 8 (HeaderAndFooterLayout.java:33,104-120).
	const FMCRichText TitleText = MCPlainText(MCLang(TEXT("selectWorld.title")));
	L.String(TitleText, (GuiW - L.WidthOf(TitleText)) / 2, 8, -1);
	// Search box (SelectWorldScreen.java:55,61): 200x20 centred at y = 21, hint gui.selectWorld.search, initial focus (:135-140).
	SearchBox.bFocused = bEditFocus;
	SearchBox.Draw(L, NowMs);
	// extractListBackground (AbstractSelectionList.java:229-243): blit(x = getX = 0, y = getY, u = getRight, v = getBottom + scrollAmount, w = getWidth, h = getHeight, 32, 32).
	L.Texture(TEXT("textures/gui/menu_list_background.png"), 0, ListY(), GuiW, Bottom + (int32)ScrollAmount, GuiW, ListH(), 32, 32);
	// enableScissor (AbstractSelectionList.java:245-252): each corner clamped to the screen; x = 0 is already clamped.
	L.Clip(FMath::Clamp(0.0, 0.0, (double)GuiW), FMath::Clamp((double)ListY(), 0.0, (double)GuiH), FMath::Clamp((double)GuiW, 0.0, (double)GuiW), FMath::Clamp((double)Bottom, 0.0, (double)GuiH));
	// extractListItems (AbstractSelectionList.java:349-355): the rows overlapping the list.
	for (int32 I = 0; I < RowCount(); ++I)
	{
		const int32 Top = RowTop(I);
		if (Top + 36 < ListY() || Top > Bottom) continue; // child.getY() + getHeight() >= getY() && getY() <= getBottom (:351)
		const bool bHovered = My >= ListY() && My < Bottom && Mx >= RowLeft() && Mx < RowLeft() + RowWidth() && My >= Top && My < Top + 36; // the entry rectangle (:164-172 isMouseOver)
		const int32 W = bLoading && I == 0 ? -1 : I - (bLoading ? 1 : 0); // row 0 is the LoadingHeader while it is shown (WorldSelectionList.java:128)
		const bool bSelected = W >= 0 && W == Selected;
		// extractItem (:357-368): selection outline -1 when the list is keyboard-focused, else -8355712; a hovered entry gets -8355712 when the mouse is the last input (no input-type state here).
		if (bSelected || bHovered)
		{
			const int32 OutlineColor = bSelected ? (bKeyboardFocus ? -1 : -8355712) : -8355712;
			L.Fill(RowLeft(), Top, RowLeft() + RowWidth(), Top + 36, OutlineColor);         // extractSelection (:370-377)
			L.Fill(RowLeft() + 1, Top + 1, RowLeft() + RowWidth() - 1, Top + 35, -16777216); // inner fill 0xFF000000
		}
		const int32 CX = RowLeft() + 2, CY = Top + 2; // getContentX / getContentY (AbstractSelectionList.java:470-476)
		if (W < 0)
		{
			// LoadingHeader.extractContent (WorldSelectionList.java:366-374): label centred on the SCREEN width at contentY + (contentHeight - 9)/2, dots below it.
			const FMCRichText Label = MCPlainText(MCLang(TEXT("selectWorld.loading_list"))); // LOADING_LABEL (:358)
			const int32 LabelY = CY + (32 - 9) / 2;                                          // :368, contentHeight = 36 - 4 (AbstractSelectionList.java:488-490)
			L.String(Label, (GuiW - L.WidthOf(Label)) / 2, LabelY, -1);                      // :367,369
			const int32 DotIndex = (int32)((int64)(NowMs / 300.0) % 4);                      // LoadingDotsText.get (LoadingDotsText.java:4-9)
			static const TCHAR* const DotFrames[4] = { TEXT("O o o"), TEXT("o O o"), TEXT("o o O"), TEXT("o O o") };
			const FMCRichText Dots = MCPlainText(DotFrames[DotIndex]);
			L.String(Dots, (GuiW - L.WidthOf(Dots)) / 2, LabelY + 9, -8355712);              // :370-373
			continue;
		}
		const FEntry& E = Worlds[W];
		const int32 TX = RowLeft() + 37;      // getTextX = getContentX + 32 + 3 (WorldListEntry.java:566-568)
		const int32 MaxTW = RowWidth() - 37 - 2; // maxTextWidth (:419) is computed in the constructor, where the entry is still at x = 0: getTextX = 2 + 32 + 3
		// worldNameText (WorldListEntry.java:420-425,495-496) at contentY + 1.
		FMCTextLine NameLine; NameLine.X = TX; NameLine.Y = CY + 1; NameLine.W = MaxTW; NameLine.H = 9; NameLine.MaxWidth = MaxTW;
		NameLine.Text = MCPlainText(MCEntryName(E));
		NameLine.Draw(L, NowMs);
		// idAndLastPlayedText (:427-439,497-498) at contentY + 9 + 3, withColor(-8355712) (:434).
		FMCRichText IdRuns = MCPlainText(MCIdAndDate(E));
		if (IdRuns.Num()) { IdRuns[0].bHasColor = true; IdRuns[0].Color = 0x808080; } // -8355712 = 0xFF808080, the run colour is the RGB part
		FMCTextLine IdLine; IdLine.X = TX; IdLine.Y = CY + 12; IdLine.W = MaxTW; IdLine.H = 9; IdLine.MaxWidth = MaxTW; IdLine.Text = IdRuns;
		IdLine.Draw(L, NowMs);
		// infoText (:441-446,499-500) at contentY + 9 + 9 + 3, mergeStyles base -8355712 (:441).
		FMCTextLine InfoLine; InfoLine.X = TX; InfoLine.Y = CY + 21; InfoLine.W = MaxTW; InfoLine.H = 9; InfoLine.MaxWidth = MaxTW;
		InfoLine.Text = MCWorldInfo(E);
		InfoLine.Draw(L, NowMs);
		// setTooltip on the too-wide strings (:423-425,437-439,444-446): the widget rectangle is x..x+maxWidth, 9 high.
		if (bHovered)
		{
			if (L.WidthOf(NameLine.Text) > MaxTW && Mx >= TX && Mx < TX + MaxTW && My >= CY + 1 && My < CY + 10) Tooltip.Add(NameLine.Text);
			else if (L.WidthOf(IdLine.Text) > MaxTW && Mx >= TX && Mx < TX + MaxTW && My >= CY + 12 && My < CY + 21) Tooltip.Add(IdLine.Text);
			else if (L.WidthOf(InfoLine.Text) > MaxTW && Mx >= TX && Mx < TX + MaxTW && My >= CY + 21 && My < CY + 30) Tooltip.Add(InfoLine.Text);
		}
		// Icon blit at (contentX, contentY, 0, 0, 32, 32, 32, 32) (:501); FaviconTexture.forWorld (FaviconTexture.java:27-34), missing -> unknown_server.png (:13).
		const FString IconPath = E.IconKey.IsEmpty() ? FString(TEXT("textures/misc/unknown_server.png")) : E.IconKey;
		L.Texture(IconPath, CX, CY, 0, 0, 32, 32, 32, 32);
		if (bHovered)
		{
			// WorldListEntry.extractContent hover state (:502-563), SINGLEPLAYER only.
			L.Fill(CX, CY, CX + 32, CY + 32, -1601138544); // :503 0xA0505050
			const int32 RelX = Mx - CX, RelY = My - CY;
			const bool bOverIcon = RelX >= 0 && RelX < 32 && RelY >= 0 && RelY < 32; // mouseOverIcon (SelectableEntry.java:4-6)
			const TCHAR* JoinSprite = bOverIcon ? TEXT("world_list/join_highlighted") : TEXT("world_list/join");                 // :83-84,507
			const TCHAR* WarningSprite = bOverIcon ? TEXT("world_list/warning_highlighted") : TEXT("world_list/warning");         // :81-82,508
			const TCHAR* ErrorSprite = bOverIcon ? TEXT("world_list/error_highlighted") : TEXT("world_list/error");               // :77-78,509
			const TCHAR* MarkedJoinSprite = bOverIcon ? TEXT("world_list/marked_join_highlighted") : TEXT("world_list/marked_join"); // :79-80,510
			if (E.Kind != EKind::Normal) // :511-515: corrupted and symlink get error + marked join and return
			{
				L.Sprite(ErrorSprite, CX, CY, 32, 32);
				L.Sprite(MarkedJoinSprite, CX, CY, 32, 32);
				continue;
			}
			if (E.bLocked) // :517-521
			{
				L.Sprite(ErrorSprite, CX, CY, 32, 32);
				if (bOverIcon) MCPushSplitTooltip(MCLang(TEXT("selectWorld.locked")), MCRedRGB, Tooltip); // WORLD_LOCKED_TOOLTIP (:90) RED
			}
			else if (MCRequiresManualConversion(E)) // :522-526
			{
				L.Sprite(ErrorSprite, CX, CY, 32, 32);
				if (bOverIcon) MCPushSplitTooltip(MCLang(TEXT("selectWorld.conversion.tooltip")), MCRedRGB, Tooltip); // WORLD_REQUIRES_CONVERSION (:91) RED
			}
			else if (!MCIsCompatible(E)) // :527-531
			{
				L.Sprite(ErrorSprite, CX, CY, 32, 32);
				if (bOverIcon) MCPushSplitTooltip(MCLang(TEXT("selectWorld.incompatible.tooltip")), MCRedRGB, Tooltip); // INCOMPATIBLE_VERSION_TOOLTIP (:92) RED
			}
			else if (MCShouldBackup(E)) // :532-556
			{
				L.Sprite(MarkedJoinSprite, CX, CY, 32, 32); // :533
				if (MCIsDowngrade(E))
				{
					L.Sprite(ErrorSprite, CX, CY, 32, 32); // :535
					if (bOverIcon) // :536-542: the two fromNewer tooltip lines, RED (:86-87)
					{
						FMCRichText T1 = MCPlainText(MCLang(TEXT("selectWorld.tooltip.fromNewerVersion1")));
						FMCRichText T2 = MCPlainText(MCLang(TEXT("selectWorld.tooltip.fromNewerVersion2")));
						T1[0].bHasColor = true; T1[0].Color = MCRedRGB;
						T2[0].bHasColor = true; T2[0].Color = MCRedRGB;
						Tooltip.Add(T1);
						Tooltip.Add(T2);
					}
				}
				else if (!MCCurrentStable) // :543-551: the snapshot warning, only on a non-stable build
				{
					L.Sprite(WarningSprite, CX, CY, 32, 32);
					if (bOverIcon) // the two snapshot tooltip lines, GOLD (:88-89)
					{
						FMCRichText T1 = MCPlainText(MCLang(TEXT("selectWorld.tooltip.snapshot1")));
						FMCRichText T2 = MCPlainText(MCLang(TEXT("selectWorld.tooltip.snapshot2")));
						T1[0].bHasColor = true; T1[0].Color = MCGoldRGB;
						T2[0].bHasColor = true; T2[0].Color = MCGoldRGB;
						Tooltip.Add(T1);
						Tooltip.Add(T2);
					}
				}
				// handleCursor (:554-556) has no GUI list op.
			}
			else
			{
				L.Sprite(JoinSprite, CX, CY, 32, 32); // :557-558; handleCursor (:559-561) has no GUI list op
			}
		}
	}
	L.Unclip(); // disableScissor (AbstractSelectionList.java:220)
	// extractListSeparators (AbstractSelectionList.java:225-227 -> Screen.java:512-519): header at top - 2, footer at bottom, height 2.
	L.Texture(TEXT("textures/gui/header_separator.png"), 0, ListY() - 2, 0, 0, GuiW, 2, 32, 2);
	L.Texture(TEXT("textures/gui/footer_separator.png"), 0, Bottom, 0, 0, GuiW, 2, 32, 2);
	// extractScrollbar (AbstractScrollArea.java:115-140): only when scrollable.
	if (MaxScroll() > 0)
	{
		L.Sprite(TEXT("widget/scroller_background"), ScrollBarX(), ListY(), 6, ListH());
		L.Sprite(TEXT("widget/scroller"), ScrollBarX(), ScrollBarY(), 6, ScrollerHeight());
	}
	// Footer buttons last (SelectWorldScreen.java:75 visitWidgets order: header, contents, footer).
	TArray<FMCButton> Btns;
	FooterButtons(Btns);
	for (const FMCButton& B : Btns) B.Draw(L, Mx, My, NowMs);
}

// mouseClicked: the scroll bar grab first (AbstractScrollArea.java:70-77), then the search box, then the entry under the point, then the footer buttons.
FMCWorldListScreen::EAction FMCWorldListScreen::Click(int32 Mx, int32 My, bool bDouble)
{
	LastMx = Mx;
	LastMy = My;
	bScrolling = MaxScroll() > 0 && Mx >= ScrollBarX() && Mx <= ScrollBarX() + 6 && My >= ListY() && My < ListBottom(); // isOverScrollbar (AbstractScrollArea.java:75-77)
	if (bScrolling) return EAction::None; // the grab is handled by Drag
	// The search box (SelectWorldScreen.java:55): a click focuses it (EditBox.onClick :406-413).
	if (Mx >= SearchBox.X && My >= SearchBox.Y && Mx < SearchBox.X + SearchBox.W && My < SearchBox.Y + SearchBox.H)
	{
		bEditFocus = true;
		bKeyboardFocus = false;
		SearchBox.Click((double)Mx, false);
		return EAction::None;
	}
	int32 HitRow = INDEX_NONE; // getEntryAtPosition: the first entry whose rectangle contains the point
	for (int32 I = 0; My >= ListY() && My < ListBottom() && I < RowCount(); ++I)
	{
		const int32 Top = RowTop(I);
		if (Mx >= RowLeft() && My >= Top && Mx < RowLeft() + RowWidth() && My < Top + 36) { HitRow = I; break; }
	}
	if (HitRow != INDEX_NONE)
	{
		if (bLoading && HitRow == 0) return EAction::None; // the LoadingHeader only selects (WorldSelectionList.Entry.mouseClicked)
		const int32 W = HitRow - (bLoading ? 1 : 0);
		bEditFocus = false; bKeyboardFocus = true; // only a click that hit something moves the focus (ContainerEventHandler.java:39-55)
		Selected = W; // the click routes the selection, onEntrySelect -> updateButtonStatus (SelectWorldScreen.java:70; WorldSelectionList.java:251-256)
		const FEntry& E = Worlds[W];
		const int32 CX = RowLeft() + 2, CY = RowTop(HitRow) + 2;
		const int32 RelX = Mx - CX, RelY = My - CY;
		// WorldListEntry.mouseClicked (WorldSelectionList.java:570-589): left button only (the caller passes left), canInteract = primaryActionActive (:605-607), double click or the icon joins.
		if (MCPrimaryActionActive(E) && (bDouble || (RelX >= 0 && RelX < 32 && RelY >= 0 && RelY < 32))) { MCUi_Mark(); return EAction::Join; } // :580 click sound; // mouseOverIcon (SelectableEntry.java:4-6); joinWorld (:609-617)
		return EAction::None;
	}
	// Footer buttons (SelectWorldScreen.java:84-103), in widget order.
	TArray<FMCButton> Btns;
	FooterButtons(Btns);
	for (int32 I = 0; I < Btns.Num(); ++I)
	{
		if (!Btns[I].Hit(Mx, My)) continue;
		bEditFocus = bKeyboardFocus = false; // isActive() && areCoordinatesInRectangle (AbstractWidget.java:122-125)
		switch (I)
		{
		case 0: return EAction::Join;     // playWorldButton -> joinWorld the selected entry (:84)
		case 1: return EAction::Create;   // create -> CreateWorldScreen.openFresh (:85-87)
		case 2: return EAction::Edit;     // edit -> editWorld (:88-92)
		case 3: return EAction::Delete;   // delete -> deleteWorld (:93-97)
		case 4: return EAction::Recreate; // recreate -> recreateWorld (:98-102)
		case 5: return EAction::Back;     // gui.back -> setScreen(lastScreen) (:103,142-145)
		default: break;
		}
	}
	return EAction::None;
}

// mouseScrolled: the list scrolls (AbstractScrollArea.java:28-35); scrollRate = defaultEntryHeight / 2 = 36 / 2 = 18 (AbstractSelectionList.java:40,115).
void FMCWorldListScreen::Wheel(double ScrollY)
{
	if (!MCGui_MouseIn(0, ListY(), GuiW, ListBottom())) return; // the wheel turns the list only while the mouse is over it (ContainerEventHandler.java:79-81)
	if (MaxScroll() > 0) SetScrollAmount(ScrollAmount - ScrollY * 18.0);
}

// mouseDragged on the scroll bar (AbstractScrollArea.java:38-55): clamp at the ends, else move by dY * maxScroll / max(1, height - scrollerHeight).
void FMCWorldListScreen::Drag(int32 Mx, int32 My, double dY)
{
	if (!bScrolling) return;
	if (My < ListY()) SetScrollAmount(0.0);                           // event.y() < getY() (:40-41)
	else if (My > ListBottom()) SetScrollAmount((double)MaxScroll()); // event.y() > getBottom() (:42-43)
	else
	{
		const double Max = (double)FMath::Max(1, MaxScroll());          // Math.max(1, maxScrollAmount) (:45)
		const double YDragScale = Max / (double)FMath::Max(1, ListH() - ScrollerHeight()); // (:46-47)
		SetScrollAmount(ScrollAmount + dY * YDragScale);                // (:48)
	}
}

// onRelease (AbstractScrollArea.java:58-60).
void FMCWorldListScreen::Release() { bScrolling = false; }

// keyPressed: Escape closes first (Screen.java:135-138; SelectWorldScreen.onClose :142-145), the focused search box takes the rest, then the entry keys. Vk = 41 Escape, 40 Enter / 44 Space / 88 selection, 82 Up / 81 Down, 1073741906 / 1073741905 arrow Up / Down (InputConstants.java:190).
FMCWorldListScreen::EAction FMCWorldListScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Vk == 41) return EAction::Close; // isEscape -> onClose; the edit box does not consume it
	if (bEditFocus && (Vk == 9 || Vk == 81 || Vk == 1073741905)) // Tab and Down leave the box for the list: its selection, else the first entry (ObjectSelectionList.java:36-42)
	{
		if (!Worlds.Num()) return EAction::None;
		bEditFocus = false; bKeyboardFocus = true; if (!Worlds.IsValidIndex(Selected)) Selected = 0;
		ScrollToSelected(); return EAction::SelectDown;
	}
	if (bEditFocus) { const FString Old = SearchBox.Value; SearchBox.Key(Vk, bShift, bCtrl, Clipboard); if (SearchBox.Value != Old) Refilter(); return EAction::None; } // EditBox.keyPressed (EditBox.java:285-357)
	const bool bSel = Vk == 40 || Vk == 44 || Vk == 88; // isSelection (InputWithModifiers.java:18-20)
	if (bSel) // WorldListEntry.keyPressed (WorldSelectionList.java:591-603): selection + canInteract -> joinWorld
	{
		if (Worlds.IsValidIndex(Selected) && MCPrimaryActionActive(Worlds[Selected])) return EAction::Join;
		return EAction::None;
	}
	const bool bUp = Vk == 82 || Vk == 1073741906;  // isUp (InputWithModifiers.java:38-40)
	const bool bDown = Vk == 81 || Vk == 1073741905; // isDown (:42-44)
	if (bUp || bDown) // arrow focus navigation (ObjectSelectionList.java:22-46, AbstractSelectionList.java:316-347)
	{
		bKeyboardFocus = true;
		if (!Worlds.Num()) return EAction::None; // the LoadingHeader alone is not selectable in practice; no worlds = nothing to move to
		if (!Worlds.IsValidIndex(Selected)) Selected = bDown ? 0 : Worlds.Num() - 1; // first focus takes the first / last entry (:36-42)
		else Selected = bDown ? Selected + 1 : Selected - 1;
		if (Selected >= Worlds.Num() || Selected < 0) { Selected = -1; bKeyboardFocus = false; bEditFocus = bUp; } // (:31-35)
		ScrollToSelected(); // setSelected scrolls when clipped (AbstractSelectionList.java:49-58)
		return bDown ? EAction::SelectDown : EAction::SelectUp;
	}
	return EAction::None;
}

// charTyped into the search box; the responder refilters the list (SelectWorldScreen.java:56-60, EditBox.java:369-383).
void FMCWorldListScreen::Char(TCHAR C)
{
	const FString Old = SearchBox.Value;
	SearchBox.Char(C);
	if (SearchBox.Value != Old) Refilter(); // updateFilter only refilters on a change (WorldSelectionList.java:188-194)
}

// level.dat is gzip NBT (LevelStorageSource.java:271-273 NbtIo.readCompressed): inflate the gzip stream directly (same approach as UMCConnection::DecompressPayload, MCConnection.cpp:629-669), then the Data tag is read.
bool MCWorldList_ReadLevelDat(const TArray<uint8>& Gz, FMCWorldListScreen::FEntry& Out)
{
	TArray<uint8> Raw;
	Raw.SetNumUninitialized(16 * 1024 * 1024); // decompressed scratch; level.dat bodies stay far below this
	z_stream S;
	FMemory::Memzero(&S, sizeof(S));
	S.next_in = const_cast<Bytef*>(Gz.GetData());
	S.avail_in = Gz.Num();
	S.next_out = Raw.GetData();
	S.avail_out = Raw.Num();
	const int InitR = inflateInit2(&S, 16 + MAX_WBITS); // 16 + MAX_WBITS = gzip wrapper, matching NbtIo.readCompressed
	const int R = InitR == Z_OK ? inflate(&S, Z_FINISH) : InitR;
	if (InitR == Z_OK) inflateEnd(&S);
	const int32 N = R >= Z_OK ? (int32)S.total_out : 0; // total_out is the truth, as in DecompressPayload
	if (N <= 0) return false;
	Raw.SetNum(N);
	if (N > 3 && Raw[0] == 10) { const int32 NameLen = (Raw[1] << 8) | Raw[2]; if (3 + NameLen >= N) return false; Raw.RemoveAt(1, 2 + NameLen); } // a file root carries a name (NbtIo.readUnnamedTag skips it), the network form read below does not
	FNbtTag Root;
	FMCReader Reader(Raw);
	if (!FMCNbt_ReadTag(Reader, Root, true)) return false;
	const FNbtTag* Data = Root.Find(TEXT("Data")); // root.getCompoundOrEmpty("Data") (LevelStorageSource.java:277)
	if (!Data || Data->Type != ENbtType::Compound) return false;
	const FNbtTag* VTag = Data->Find(TEXT("version")); // LevelVersion.parse reads Data."version" asInt(0) (LevelVersion.java:25)
	if (VTag && VTag->Type == ENbtType::Int) Out.DataVersion = VTag->I;
	if (Out.DataVersion != 19132 && Out.DataVersion != 19133) return false; // "Unknown data version" (makeLevelSummary), a corrupted summary
	const FNbtTag* SV = Data->Find(TEXT("DataVersion")); Out.SavedVersion = SV && SV->Type == ENbtType::Int ? SV->I : -1; // NbtUtils.getDataVersion
	if (const FNbtTag* T = Data->Find(TEXT("LevelName")); T && T->Type == ENbtType::String) Out.Name = T->Str; // LevelSettings.parse
	const FNbtTag* LPTag = Data->Find(TEXT("LastPlayed")); // asLong(0) (LevelVersion.java:26)
	Out.LastPlayedMs = LPTag && LPTag->Type == ENbtType::Long ? LPTag->L : 0;
	const FNbtTag* Ver = Data->Find(TEXT("Version")); // the Version compound (LevelVersion.java:31-36)
	if (!Ver || Ver->Type != ENbtType::Compound) Out.MinecraftVersionId = 0; // no Version at all: name "", id 0
	else
	{
		Out.VersionName = MC_VERSION_NAME; // the current name when only Name is missing
		if (const FNbtTag* T = Ver->Find(TEXT("Name")); T && T->Type == ENbtType::String) Out.VersionName = T->Str; // :33 asString
		if (const FNbtTag* T = Ver->Find(TEXT("Id")); T && T->Type == ENbtType::Int) Out.MinecraftVersionId = T->I; // :34 asInt(current data version)
		if (const FNbtTag* T = Ver->Find(TEXT("Series")); T && T->Type == ENbtType::String) Out.Series = T->Str;    // :35 asString("main")
	}
	const FNbtTag* GTTag = Data->Find(TEXT("GameType")); // LevelSettings.parse: GameType.byId(asInt(0)) (LevelSettings.java:12)
	const int32 GT = GTTag && GTTag->Type == ENbtType::Int ? GTTag->I : 0;
	Out.GameMode = GT == 1 ? TEXT("creative") : GT == 2 ? TEXT("adventure") : GT == 3 ? TEXT("spectator") : TEXT("survival"); // GameType.java:18-21
	const FNbtTag* DS = Data->Find(TEXT("difficulty_settings")); // :16 CODEC orElse DEFAULT
	Out.bHardcore = DS && DS->Type == ENbtType::Compound && DS->Find(TEXT("hardcore")) && DS->Find(TEXT("hardcore"))->Type == ENbtType::Byte && DS->Find(TEXT("hardcore"))->B; // DEFAULT hardcore false (LevelSettings.java:59)
	if (!DS) if (const FNbtTag* H = Data->Find(TEXT("hardcore")); H && H->Type == ENbtType::Byte) Out.bHardcore = H->B != 0; // worlds from before the data fixer moved it
	if (DS && DS->Type == ENbtType::Compound) if (const FNbtTag* DTag = DS->Find(TEXT("difficulty")); DTag && DTag->Type == ENbtType::String) Out.Difficulty = DTag->Str; // :62 fieldOf("difficulty"), StringRepresentable key peaceful/easy/normal/hard (Difficulty.java:11-14)
	if (!DS) if (const FNbtTag* DOld = Data->Find(TEXT("Difficulty")); DOld && DOld->Type == ENbtType::Int) Out.Difficulty = DOld->I == 0 ? TEXT("peaceful") : DOld->I == 1 ? TEXT("easy") : DOld->I == 3 ? TEXT("hard") : TEXT("normal"); // pre-data-fix int key, asInt(2) default normal (LevelDatDifficultyFix.java:22-29)
	const FNbtTag* AC = Data->Find(TEXT("allowCommands")); // :17 asBoolean(gameType == CREATIVE)
	Out.bCheats = AC && AC->Type == ENbtType::Byte ? AC->B != 0 : GT == 1;
	const FNbtTag* EF = Data->Find(TEXT("enabled_features")); // LevelStorageSource.java:330-341: list of strings, unknown ids ignored
	// FeatureFlags.java:33-42: the "main" registry knows vanilla, trade_rebalance, redstone_experiments, minecart_improvements; experimental = any known flag other than vanilla (:28-30).
	if (EF && EF->Type == ENbtType::List)
	{
		for (const TUniquePtr<FNbtTag>& T : EF->List)
		{
			if (!T || T->Type != ENbtType::String) continue;
			const FString Id = T->Str.Contains(TEXT(":")) ? T->Str.RightChop(T->Str.Find(TEXT(":")) + 1) : T->Str; // Identifier namespace stripped
			if (Id == TEXT("trade_rebalance") || Id == TEXT("redstone_experiments") || Id == TEXT("minecart_improvements")) { Out.bExperimental = true; break; }
		}
	}
	// bLocked is the session lock, not in level.dat; IconKey (FaviconTexture.forWorld, FaviconTexture.java:27-34) and Kind (corrupted / symlink, LevelStorageSource.java:275-297) are set by the caller.
	return true;
}