// Q216: CreateFlatWorldScreen.java + PresetFlatWorldScreen.java. Line cites are to those two files unless another file is named.
#include "Gui/MCFlatWorldScreens.h"
#include "Gui/MCGuiDraw.h" // MCGui_MouseIn
#include "Gui/MCBuffetWorldScreen.h" // MCBiome_Exists
#include "MCUnreal.h"
#include "Generated/MCItemIcons.generated.h" // MCItemIcons::GItemNames / GItemCount (MCItemIcons.generated.h:1742)
#include "World/MCBlockRegistry.h"           // GMCBlockRegistry block lookup for the fromString block ids (MCBlockRegistry.h:136)

// DimensionType.Y_SIZE = (1 << BlockPos.PACKED_Y_LENGTH) - 32 = (1 << 12) - 32 = 4064
// (DimensionType.java:46-48; BlockPos.java:43-46: PACKED_HORIZONTAL_LENGTH = 1 + log2(2^25) = 26, PACKED_Y_LENGTH = 64 - 52 = 12).
static const int32 MCFG_YSize = 4064;

// Component.translatable(key, args): each %s takes the next argument in order (MCLangArgs verbatim, MCCreateWorldScreen.cpp:15-25)
static FString MCFGArgs(const TCHAR* Key, const TArray<FString>& Args)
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

// ItemId of a bare item name; GItemNames order = item wire id (MCItemIcons.generated.h:1742; the GMCreative_ItemId pattern, MCCreativeStacks.cpp:69-79)
static int32 MCFG_ItemId(const FString& Name)
{
	static TMap<FString, int32> Cache;
	if (const int32* Found = Cache.Find(Name)) return *Found;
	int32 Id = -1;
	for (int32 I = 0; I < (int32)MCItemIcons::GItemCount; ++I)
		if (FString(UTF8_TO_TCHAR(MCItemIcons::GItemNames[I])) == Name) { Id = I; break; }
	Cache.Add(Name, Id);
	return Id;
}

// LayerEntry.getDisplayItem (CreateFlatWorldScreen.java:223-234)
static int32 MCFG_DisplayItem(const FString& Block)
{
	const FString Path = Block.Mid(Block.Find(TEXT(":")) + 1); // the registered name after the namespace
	if (Path == TEXT("water")) return MCFG_ItemId(TEXT("water_bucket")); // :226-227 Items.WATER_BUCKET
	if (Path == TEXT("lava")) return MCFG_ItemId(TEXT("lava_bucket"));   // :228-229 Items.LAVA_BUCKET
	return MCFG_ItemId(Path);
}

// Integer.parseInt: optional sign then digits, int32 range, else NumberFormatException (PresetFlatWorldScreen.java:76-81)
static bool MCFG_ParseInt(const FString& S, int32& Out)
{
	int32 I = 0;
	bool bNeg = false;
	if (S.Len() && (S[0] == TEXT('-') || S[0] == TEXT('+'))) { bNeg = S[0] == TEXT('-'); I = 1; }
	if (I >= S.Len()) return false;
	int64 V = 0;
	for (; I < S.Len(); ++I)
	{
		if (S[I] < TEXT('0') || S[I] > TEXT('9')) return false;
		V = V * 10 + (S[I] - TEXT('0'));
		if (V > 1000000000000000000LL) return false; // int64 guard against a huge digit run
	}
	const int64 Signed = bNeg ? -V : V; // the int32 range check Integer.parseInt does at the end (:76-81)
	if (Signed < -2147483648LL || Signed > 2147483647LL) return false;
	Out = (int32)Signed;
	return true;
}

// getLayerInfoFromString (PresetFlatWorldScreen.java:69-104); false = null (bad height, invalid or unknown block id).
static bool MCFG_LayerFromString(const FString& Input, int32 FirstFree, FMCFlatLayer& Out)
{
	// Splitter.on('*').limit(2) (:70): the first '*' splits, any later '*' stays in the block id
	const int32 Star = Input.Find(TEXT("*"));
	FString BlockId;
	int32 Height = 1;
	if (Star != INDEX_NONE)
	{
		if (!MCFG_ParseInt(Input.Left(Star), Height)) return false; // Integer.parseInt(parts.get(0)) (:77), NFE -> null (:78-81)
		Height = FMath::Max(Height, 0);                             // Math.max(parseInt, 0) (:77)
		BlockId = Input.Mid(Star + 1);                              // blockId = parts.get(1) (:74)
	}
	else BlockId = Input;                                           // blockId = parts.get(0), height = 1 (:82-85)
	const int32 FirstAbove = FMath::Min(FirstFree + Height, MCFG_YSize); // Math.min(firstFree + height, DimensionType.Y_SIZE) (:87)
	Out.Height = FirstAbove - FirstFree;                            // actualHeight (:88)
	// Identifier.parse(blockId) + the block registry (:90-103): a malformed id throws, an unknown block is empty -> null
	const int32 Colon = BlockId.Find(TEXT(":"));
	if (Colon == INDEX_NONE || Colon + 1 >= BlockId.Len()) return false; // Identifier.parse throws without namespace:path (:91-96)
	if (BlockId.Left(Colon) != TEXT("minecraft")) return false;          // no other namespace has blocks (blocks.get, :92)
	const FString Path = BlockId.Mid(Colon + 1);
	for (const FMCBlockState& S : GMCBlockRegistry.States) // the registry lookup by registered name (:92)
		if (S.Name == Path) { Out.Block = BlockId; return true; }
	return false; // block.isEmpty -> null (:98-101)
}

// getLayersInfoFromString (PresetFlatWorldScreen.java:106-125); an empty result makes fromString fall back to getDefault (:141-143).
static TArray<FMCFlatLayer> MCFG_LayersFromString(const FString& Input)
{
	TArray<FMCFlatLayer> Result;
	TArray<FString> Depths;
	Input.ParseIntoArray(Depths, TEXT(","), false); // input.split(",") (:108); bInCullEmpty=false keeps the empty parts Java keeps
	while (Depths.Num() && Depths.Last().IsEmpty()) Depths.Pop(); // String.split drops the trailing empty strings
	int32 FirstFree = 0;
	for (const FString& Depth : Depths)
	{
		FMCFlatLayer Layer;
		if (!MCFG_LayerFromString(Depth, FirstFree, Layer)) return TArray<FMCFlatLayer>(); // layer == null -> emptyList (:112-115)
		const int32 MaxHeight = MCFG_YSize - FirstFree; // DimensionType.Y_SIZE - firstFree (:117)
		if (MaxHeight > 0)
		{
			if (Layer.Height > MaxHeight) Layer.Height = MaxHeight; // heightLimited (FlatLayerInfo.java:39-41, :119)
			Result.Add(Layer);
			FirstFree += Layer.Height; // (:120)
		}
	}
	return Result;
}

// save (PresetFlatWorldScreen.java:161-175): the layers joined with "," by FlatLayerInfo.toString + ";" + the biome registry identifier.
FString MCFlat_Save(const FMCFlatWorldResult& R)
{
	FString S;
	for (int32 I = 0; I < R.Layers.Num(); ++I)
	{
		if (I > 0) S += TEXT(","); // :165-167
		const FMCFlatLayer& L = R.Layers[I];
		// FlatLayerInfo.toString (FlatLayerInfo.java:43-46): (height != 1 ? height + "*" : "") + block.getRegisteredName()
		S += L.Height != 1 ? FString::Printf(TEXT("%d*%s"), L.Height, *L.Block) : L.Block;
	}
	S += TEXT(";") + R.Biome; // :172-173
	return S;
}

// fromString (PresetFlatWorldScreen.java:127-159)
FMCFlatWorldResult MCFlat_FromString(const FString& Definition, const FMCFlatExtras& Settings)
{
	FMCFlatWorldResult Default; // getDefault: bedrock 1, dirt 2, grass 1 bottom-to-top + plains (FlatLevelGeneratorSettings.java:207-223)
	Default.Layers = { { 1, TEXT("minecraft:bedrock") }, { 2, TEXT("minecraft:dirt") }, { 1, TEXT("minecraft:grass_block") } };
	// Splitter.on(';').split (:135): Guava keeps the empty parts, so "" yields one empty part and the !hasNext branch (:136-138) never fires
	TArray<FString> Parts;
	Definition.ParseIntoArray(Parts, TEXT(";"), false);
	if (!Parts.Num()) return Default;
	const TArray<FMCFlatLayer> Layers = MCFG_LayersFromString(Parts[0]); // getLayersInfoFromString(parts.next()) (:140)
	if (!Layers.Num()) return Default; // empty -> getDefault (:141-143)
	FMCFlatWorldResult R;
	static_cast<FMCFlatExtras&>(R) = Settings; R.Layers = Layers; // settings.withBiomeAndLayers(layers, settings.structureOverrides(), biome) (:158)
	R.Biome = TEXT("minecraft:plains"); // defaultBiome = Biomes.PLAINS (:145-146, :54)
	if (Parts.Num() > 1)
	{
		// :147-156: Identifier.tryParse + the biome registry, invalid -> plains; a name without a namespace is minecraft's.
		const FString& BiomeName = Parts[1];
		if (MCBiome_Exists(BiomeName)) R.Biome = BiomeName.Contains(TEXT(":")) ? BiomeName : TEXT("minecraft:") + BiomeName; else UE_LOG(LogMCUnreal, Warning, TEXT("Invalid biome: %s"), *BiomeName);
	}
	return R;
}

// The generator-settings line of server.properties (DedicatedServerProperties.java:145,267-297 parses the JSON with
// FlatLevelGeneratorSettings.CODEC for level-type minecraft:flat). Codec field order (FlatLevelGeneratorSettings.java:37-51):
// structure_overrides optional, layers required, lakes/features optionalAlwaysPresent default false, biome lenientOptional default plains.
FString MCFlatGeneratorSettingsLine(const FMCFlatWorldResult& R)
{
	// Each layer is FlatLayerInfo.CODEC: {"height":N,"block":"minecraft:x"} (FlatLayerInfo.java:12-18)
	FString S = TEXT("generator-settings={\"layers\":[");
	for (int32 I = 0; I < R.Layers.Num(); ++I)
		S += FString::Printf(TEXT("%s{\"height\":%d,\"block\":\"%s\"}"), I > 0 ? TEXT(",") : TEXT(""), R.Layers[I].Height, *R.Layers[I].Block);
	S += FString::Printf(TEXT("],\"biome\":\"%s\",\"lakes\":%s,\"features\":%s"), *R.Biome, R.bLakes ? TEXT("true") : TEXT("false"), R.bFeatures ? TEXT("true") : TEXT("false"));
	if (!R.bAllStructures) { S += TEXT(",\"structure_overrides\":["); for (int32 I = 0; I < R.Structures.Num(); ++I) S += FString::Printf(TEXT("%s\"%s\""), I > 0 ? TEXT(",") : TEXT(""), *R.Structures[I]); S += TEXT("]"); }
	return S + TEXT("}");
}

FMCFlatWorldResult MCFlat_FromRecreate(const FString& Extra)
{
	TArray<FString> P; Extra.ParseIntoArray(P, TEXT(";"), false); FMCFlatExtras E;
	if (P.Num() >= 5) { E.bAllStructures = P[2] == TEXT("*"); E.Structures.Reset(); if (!E.bAllStructures) P[2].ParseIntoArray(E.Structures, TEXT(",")); E.bLakes = P[3] == TEXT("1"); E.bFeatures = P[4] == TEXT("1"); }
	return MCFlat_FromString(Extra, E);
}

// The nine presets of the VISIBLE tag in tag order (FlatLevelGeneratorPresetTagsProvider.java:18-27; TEST_WORLD is registered but not in the tag,
// FlatLevelGeneratorPresets.java:31). register() adds the varargs reversed (:73-75), so the settings below are bottom-to-top like the Java layersInfo.
const FMCFlatPresetScreen::FPreset* FMCFlatPresetScreen::PresetTable()
{
	static const FPreset Table[9] = {
		{ TEXT("classic_flat"), TEXT("grass_block"), { { { 1, TEXT("minecraft:bedrock") }, { 2, TEXT("minecraft:dirt") }, { 1, TEXT("minecraft:grass_block") } }, TEXT("minecraft:plains"), { TEXT("minecraft:villages") }, false, false } },        // :81-91, icon GRASS_BLOCK, PLAINS
		{ TEXT("tunnelers_dream"), TEXT("stone"), { { { 1, TEXT("minecraft:bedrock") }, { 230, TEXT("minecraft:stone") }, { 5, TEXT("minecraft:dirt") }, { 1, TEXT("minecraft:grass_block") } }, TEXT("minecraft:windswept_hills"), { TEXT("minecraft:mineshafts"), TEXT("minecraft:strongholds") }, true, false } }, // :92-103, icon STONE
		{ TEXT("water_world"), TEXT("water_bucket"), { { { 1, TEXT("minecraft:bedrock") }, { 64, TEXT("minecraft:deepslate") }, { 5, TEXT("minecraft:stone") }, { 5, TEXT("minecraft:dirt") }, { 5, TEXT("minecraft:gravel") }, { 90, TEXT("minecraft:water") } }, TEXT("minecraft:deep_ocean"), { TEXT("minecraft:ocean_ruins"), TEXT("minecraft:shipwrecks"), TEXT("minecraft:ocean_monuments") }, false, false } }, // :104-117, icon Items.WATER_BUCKET
		{ TEXT("overworld"), TEXT("short_grass"), { { { 1, TEXT("minecraft:bedrock") }, { 59, TEXT("minecraft:stone") }, { 3, TEXT("minecraft:dirt") }, { 1, TEXT("minecraft:grass_block") } }, TEXT("minecraft:plains"), { TEXT("minecraft:villages"), TEXT("minecraft:mineshafts"), TEXT("minecraft:pillager_outposts"), TEXT("minecraft:ruined_portals"), TEXT("minecraft:strongholds") }, true, true } }, // :118-135, icon SHORT_GRASS
		{ TEXT("snowy_kingdom"), TEXT("snow"), { { { 1, TEXT("minecraft:bedrock") }, { 59, TEXT("minecraft:stone") }, { 3, TEXT("minecraft:dirt") }, { 1, TEXT("minecraft:grass_block") }, { 1, TEXT("minecraft:snow") } }, TEXT("minecraft:snowy_plains"), { TEXT("minecraft:villages"), TEXT("minecraft:igloos") }, false, false } }, // :136-148, icon SNOW
		{ TEXT("bottomless_pit"), TEXT("feather"), { { { 2, TEXT("minecraft:cobblestone") }, { 3, TEXT("minecraft:dirt") }, { 1, TEXT("minecraft:grass_block") } }, TEXT("minecraft:plains"), { TEXT("minecraft:villages") }, false, false } }, // :149-159, icon Items.FEATHER
		{ TEXT("desert"), TEXT("sand"), { { { 1, TEXT("minecraft:bedrock") }, { 3, TEXT("minecraft:stone") }, { 52, TEXT("minecraft:sandstone") }, { 8, TEXT("minecraft:sand") } }, TEXT("minecraft:desert"), { TEXT("minecraft:villages"), TEXT("minecraft:desert_pyramids"), TEXT("minecraft:mineshafts"), TEXT("minecraft:strongholds") }, true, false } }, // :160-171, icon SAND
		{ TEXT("redstone_ready"), TEXT("redstone"), { { { 1, TEXT("minecraft:bedrock") }, { 3, TEXT("minecraft:stone") }, { 116, TEXT("minecraft:sandstone") } }, TEXT("minecraft:desert"), {}, false, false } }, // :172-182, icon Items.REDSTONE
		{ TEXT("the_void"), TEXT("barrier"), { { { 1, TEXT("minecraft:air") } }, TEXT("minecraft:the_void"), {}, true, false } }, // :183, icon BARRIER, Biomes.THE_VOID
	};
	return Table;
}

// RowTop: repositionEntries stacks the entry heights from getFirstEntryY = getY + 2 - scrollAmount (AbstractSelectionList.java:100-102,104-112,139-148)
int32 FMCFlatWorldScreen::RowTop(int32 Row) const
{
	int32 Y = ListY() + 2 - (int32)ScrollAmount;
	for (int32 I = 0; I < Row && I < RowCount(); ++I) Y += RowHeight(I);
	return Y;
}

// setSelected scrolls when clipped (AbstractSelectionList.java:49-58) via scrollToEntry (AbstractSelectionList.java:254-264):
// up when the top is above getY + 2, down when the bottom is below getBottom - 2.
void FMCFlatWorldScreen::ScrollToSelected()
{
	if (SelectedRow < 0 || SelectedRow >= RowCount()) return;
	const int32 TopDelta = RowTop(SelectedRow) - ListY() - 2;
	if (TopDelta < 0) SetScrollAmount(ScrollAmount + TopDelta);
	const int32 BottomDelta = ListBottom() - RowTop(SelectedRow) - RowHeight(SelectedRow) - 2;
	if (BottomDelta < 0) SetScrollAmount(ScrollAmount - BottomDelta);
}

// deleteLayer (CreateFlatWorldScreen.java:154-163)
void FMCFlatWorldScreen::DeleteLayer()
{
	if (SelectedRow < 1) return; // the button only acts on a LayerEntry (:72-76 instanceof check)
	const int32 D = SelectedRow;                       // deletedLayerIndex = children().indexOf(selectedLayerEntry) (:156)
	const int32 N = Layers.Num();
	Layers.RemoveAt(N - D);                            // layersInfo.remove(selectedLayerEntry.layerInfo) (:158): display row D is the Layers index N - D (the list shows the reversed order, :132)
	if (!Layers.Num()) SelectedRow = -1;               // setSelected(isEmpty ? null : ...) (:159)
	else SelectedRow = FMath::Min(D, Layers.Num());   // children.get(min(deletedLayerIndex, layersInfo.size())) (:159)
	// updateLayers (:160) only re-expands the per-block layers, nothing to keep here. resetRows (:144-152, :161): the selection index
	// min(D, layersInfo.size()) is always a valid children index after the rebuild (children = header + layersInfo.size()), so it stands.
}

// The footer (init :68-90): LinearLayout.vertical spacing 4 of two horizontal rows spacing 8 of 150x20 buttons; the 308x44 block is centred
// in the 64px footer frame (align 0.5/0.5, HeaderAndFooterLayout.java:34,104-120): y = GuiH - 64 + (64 - 44)/2 = GuiH - 54, second row + 24.
void FMCFlatWorldScreen::FooterButtons(TArray<FMCButton>& Out) const
{
	const int32 GridX = (GuiW - 308) / 2, Row1Y = GuiH - 54, Row2Y = GuiH - 30;
	FMCButton B;
	B.Text = MCPlainText(MCLang(TEXT("createWorld.customize.flat.removeLayer"))); B.X = GridX; B.Y = Row1Y; B.W = 150; B.H = 20; B.Id = 0;
	B.bActive = HasValidSelection(); // active = hasValidSelection (:72-76, :106-110)
	Out.Add(B);
	B.Text = MCPlainText(MCLang(TEXT("createWorld.customize.presets"))); B.X = GridX + 158; B.Y = Row1Y; B.Id = 1; B.bActive = true; // :77-81 opens PresetFlatWorldScreen
	Out.Add(B);
	B.Text = MCPlainText(MCLang(TEXT("gui.done"))); B.X = GridX; B.Y = Row2Y; B.Id = 2; // :82-86 GUI_DONE -> applySettings + onClose
	Out.Add(B);
	B.Text = MCPlainText(MCLang(TEXT("gui.cancel"))); B.X = GridX + 158; B.Y = Row2Y; B.Id = 3; // :87-90 GUI_CANCEL -> onClose
	Out.Add(B);
}

void FMCFlatWorldScreen::Wheel(double ScrollY) { if (MaxScroll() > 0 && MCGui_MouseIn(0, ListY(), GuiW, ListBottom())) SetScrollAmount(ScrollAmount - ScrollY * 12.0); }
void FMCFlatWorldScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	SetScrollAmount(ScrollAmount); // refreshScrollAmount: the window may be higher now
	const int32 Bottom = ListBottom();
	// Title (init :66 addTitleHeader; HeaderAndFooterLayout.java:130-132): the 9-high StringWidget is centred in the 33px header frame
	// (align 0.5/0.5, HeaderAndFooterLayout.java:33): y = (33 - 9)/2 = 12. TITLE = createWorld.customize.flat.title (:28).
	const FMCRichText Title = MCPlainText(MCLang(TEXT("createWorld.customize.flat.title")));
	L.Centered(Title, GuiW / 2, 12, -1);
	// extractListBackground (AbstractSelectionList.java:229-243): blit at (getX = 0, getY, getRight, getBottom + scrollAmount, width, height, 32, 32).
	L.Texture(TEXT("textures/gui/menu_list_background.png"), 0, ListY(), GuiW, Bottom + (int32)ScrollAmount, GuiW, ListH(), 32, 32);
	// enableScissor (AbstractSelectionList.java:245-252): each corner clamped to the screen; x = 0 is already clamped.
	L.Clip(FMath::Clamp(0.0, 0.0, (double)GuiW), FMath::Clamp((double)ListY(), 0.0, (double)GuiH), FMath::Clamp((double)GuiW, 0.0, (double)GuiW), FMath::Clamp((double)Bottom, 0.0, (double)GuiH));
	// extractListItems (AbstractSelectionList.java:349-355): the rows overlapping the list.
	for (int32 I = 0; I < RowCount(); ++I)
	{
		const int32 H = RowHeight(I), Top = RowTop(I);
		if (Top + H < ListY() || Top > Bottom) continue; // child.getY() + getHeight() >= getY() && getY() <= getBottom (:351)
		const bool bHovered = My >= ListY() && My < Bottom && Mx >= RowLeft() && Mx < RowLeft() + RowWidth() && My >= Top && My < Top + H; // isMouseOver
		const bool bSelected = I == SelectedRow;
		// extractItem (:357-368): selected + keyboard focus -> -1, selected -> -8355712, hovered -> -8355712.
		if (bSelected || bHovered)
		{
			const int32 OutlineColor = bSelected ? (bKeyboardFocus ? -1 : -8355712) : -8355712;
			L.Fill(RowLeft(), Top, RowLeft() + RowWidth(), Top + H, OutlineColor);           // extractSelection (:370-377)
			L.Fill(RowLeft() + 1, Top + 1, RowLeft() + RowWidth() - 1, Top + H - 1, -16777216); // inner fill 0xFF000000
		}
		const int32 CX = RowLeft() + 2, CY = Top + 2, CR = CX + RowWidth() - 4; // getContentX / getContentY / getContentRight = contentX + contentWidth (AbstractSelectionList.java:470-500)
		if (I == 0)
		{
			// HeaderEntry.extractContent (CreateFlatWorldScreen.java:175-185): the two UNDERLINE titles (:122-123)
			FMCRichText Mat; FMCTextRun MT; MT.Text = MCLang(TEXT("createWorld.customize.flat.tile")); MT.bUnderlined = true; Mat.Add(MT);
			L.String(Mat, CX, CY, -1);                                        // LAYER_MATERIAL_TITLE at getContentX, getContentY (:177)
			FMCRichText Hgt; FMCTextRun HT; HT.Text = MCLang(TEXT("createWorld.customize.flat.height")); HT.bUnderlined = true; Hgt.Add(HT);
			L.String(Hgt, CR - L.WidthOf(Hgt), CY, -1);                       // HEIGHT_TITLE right-aligned at getContentRight - font.width (:178-184)
		}
		else
		{
			const int32 Disp = I - 1;                                         // the display index; the list shows the reversed layers (:132-136)
			const FMCFlatLayer& Layer = Layers[Layers.Num() - 1 - Disp];
			L.Sprite(TEXT("container/slot"), CX + 1, CY + 1, 18, 18);         // blitSlot -> blitSlotBg at (x + 1, y + 1) (:208, :260-268), SLOT_SPRITE container/slot (:29)
			const int32 ItemId = MCFG_DisplayItem(Layer.Block);
			if (ItemId != 0) L.Item(ItemId, CX + 2, CY + 2);                  // fakeItem at (x + 2, y + 2) when the stack is not empty (:262-264); air is empty
			const int32 TY = CY + (H - 4) / 2 - 4;                            // getContentYMiddle() - 9/2 (:209); contentHeight = H - 4, so TY = CY + 6 for H = 24
			L.String(MCPlainText(MCLang_ItemName(ItemId)), CX + 18 + 5, TY, -1); // itemStack.getHoverName() at getContentX + 18 + 5 (:210)
			// The height component (:211-218): display index 0 = top, the last = bottom, else layer
			const TCHAR* Key = Disp == 0 ? TEXT("createWorld.customize.flat.layer.top") : Disp == Layers.Num() - 1 ? TEXT("createWorld.customize.flat.layer.bottom") : TEXT("createWorld.customize.flat.layer");
			const FMCRichText Height = MCPlainText(MCFGArgs(Key, { FString::FromInt(Layer.Height) }));
			L.String(Height, CR - L.WidthOf(Height), TY, -1);                 // right-aligned at getContentRight - font.width (:220)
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
	// The footer buttons last (init :93 visitWidgets order: header, contents, footer).
	TArray<FMCButton> Btns;
	FooterButtons(Btns);
	for (const FMCButton& B : Btns) B.Draw(L, Mx, My, NowMs);
}

// mouseClicked: the scroll bar grab first (AbstractScrollArea.java:70-77), then the entry under the point, then the footer buttons.
FMCFlatWorldScreen::EAction FMCFlatWorldScreen::Click(int32 Mx, int32 My)
{
	bScrolling = MaxScroll() > 0 && Mx >= ScrollBarX() && Mx <= ScrollBarX() + 6 && My >= ListY() && My < ListBottom(); // isOverScrollbar (AbstractScrollArea.java:75-77)
	if (bScrolling) return EAction::None; // the grab is handled by the caller's drag
	for (int32 I = 0; My >= ListY() && My < ListBottom() && I < RowCount(); ++I)
	{
		const int32 Top = RowTop(I);
		if (Mx >= RowLeft() && My >= Top && Mx < RowLeft() + RowWidth() && My < Top + RowHeight(I))
		{
			// Entry.mouseClicked: the left button selects (CreateFlatWorldScreen.java:250-258); the header takes the default AbstractSelectionList.Entry
			bKeyboardFocus = true;
			SelectedRow = I;
			ScrollToSelected();
			return EAction::None;
		}
	}
	// The footer buttons (:72-90); Hit already tests active, as Button.mouseClicked does (AbstractWidget.java:122-125).
	TArray<FMCButton> Btns;
	FooterButtons(Btns);
	for (const FMCButton& B : Btns)
	{
		if (!B.Hit(Mx, My)) continue;
		switch (B.Id)
		{
		case 0: DeleteLayer(); return EAction::RemoveLayer; // :72-76
		case 1: return EAction::OpenPresets;               // :77-81 opens PresetFlatWorldScreen(this)
		case 2: return EAction::Done;                      // :82-86 applySettings(generator) + onClose
		case 3: return EAction::Cancel;                    // :87-90 onClose
		default: break;
		}
	}
	return EAction::None;
}

// keyPressed: Escape closes (Screen.java:135-138; onClose :116-119); the arrows move the selection (ObjectSelectionList.java:22-46,
// AbstractSelectionList.java:316-347). Vk = 41 Escape, 82 Up / 81 Down, 1073741906 / 1073741905 arrow Up / Down (InputConstants.java:190).
FMCFlatWorldScreen::EAction FMCFlatWorldScreen::Key(int32 Vk)
{
	if (Vk == 41) return EAction::Close;
	const bool bUp = Vk == 82 || Vk == 1073741906;  // isUp (InputWithModifiers.java:38-40)
	const bool bDown = Vk == 81 || Vk == 1073741905; // isDown (:42-44)
	if (!bUp && !bDown) return EAction::None;
	bKeyboardFocus = true;
	if (SelectedRow < 0 || SelectedRow >= RowCount()) SelectedRow = bDown ? 0 : RowCount() - 1; // the first focus takes the first / last entry (ObjectSelectionList.java:36-42)
	else SelectedRow = bDown ? SelectedRow + 1 : SelectedRow - 1;
	if (SelectedRow >= RowCount() || SelectedRow < 0) SelectedRow = -1; // walking off the end clears the selection (:31-35)
	ScrollToSelected(); // setSelected scrolls when clipped (AbstractSelectionList.java:49-58)
	return bDown ? EAction::SelectDown : EAction::SelectUp;
}

// init (PresetFlatWorldScreen.java:178-205). The export box: EditBox(font, 50, 40, width - 100, 20, shareText) (:181), setMaxLength(1230) (:182).
void FMCFlatPresetScreen::Open(const FMCFlatWorldResult& In)
{
	Export.X = 50; Export.Y = 40; Export.W = GuiW - 100; Export.H = 20; // :181
	Export.MaxLength = 1230;                                            // :182
	Export.Hint = MCLang(TEXT("createWorld.customize.presets.share"));  // the shareText component (:179); the EditBox hint is the placeholder (MCEditBox.h:11)
	Settings = In;                                                      // settings = parent.settings() (:191)
	Export.Value = MCFlat_Save(In);                                     // export.setValue(save(parent.settings())) (:190)
	// setValue truncates to maxLength then moves the cursor to the end (EditBox.java:101-110)
	if (Export.Value.Len() > Export.MaxLength) Export.Value.LeftInline(Export.MaxLength);
	// setValue -> moveCursorToEnd -> scrollTo (EditBox.java:636-654): the end of a long text is what shows.
	Export.Cursor = Export.Highlight = Export.DisplayPos = 0;
	{ FString NoClip; Export.bFocused = true; Export.Key(1073741901, false, false, NoClip); Export.bFocused = false; }
	Selected = -1; // the list starts with no selection (getSelected :45-47)
	ScrollAmount = 0;
	bEditFocus = bKeyboardFocus = false; // init focuses no widget here (:178-205)
}

void FMCFlatPresetScreen::ScrollToSelected()
{
	// setSelected scrolls when clipped (AbstractSelectionList.java:49-58) via scrollToEntry (:254-264); every row is 24 high (:239, :283)
	if (Selected < 0 || Selected >= RowCount()) return;
	const int32 TopDelta = RowTop(Selected) - ListY() - 2;
	if (TopDelta < 0) SetScrollAmount(ScrollAmount + TopDelta);
	const int32 BottomDelta = ListBottom() - RowTop(Selected) - 24 - 2;
	if (BottomDelta < 0) SetScrollAmount(ScrollAmount - BottomDelta);
}

// Entry.select (:308-313): setSelected, settings = preset.settings(), export.setValue(save(settings)), moveCursorToStart(false).
void FMCFlatPresetScreen::SelectPreset(int32 Row)
{
	if (Row < 0 || Row >= RowCount()) return;
	Selected = Row; // setSelected (:309)
	const FPreset& P = PresetTable()[Row];
	Settings = P.Settings; // settings = preset.settings() (:310)
	Export.Value = MCFlat_Save(Settings); // export.setValue(save(settings)) (:311)
	if (Export.Value.Len() > Export.MaxLength) Export.Value.LeftInline(Export.MaxLength);
	Export.Cursor = Export.Highlight = 0; // moveCursorToStart(false) (:312); no header helper, so the fields are set directly
	Export.DisplayPos = 0;
}

void FMCFlatPresetScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	SetScrollAmount(ScrollAmount); // refreshScrollAmount
	const int32 Bottom = ListBottom();
	// extractRenderState (:224-231): super draws the widgets (the list first), then the title (:227), the two labels (:228-229), then the export box again on top (:230).
	// extractListBackground (AbstractSelectionList.java:229-243).
	L.Texture(TEXT("textures/gui/menu_list_background.png"), 0, ListY(), GuiW, Bottom + (int32)ScrollAmount, GuiW, ListH(), 32, 32);
	L.Clip(FMath::Clamp((double)RowLeft(), 0.0, (double)GuiW), FMath::Clamp((double)ListY(), 0.0, (double)GuiH), FMath::Clamp((double)(RowLeft() + RowWidth()), 0.0, (double)GuiW), FMath::Clamp((double)Bottom, 0.0, (double)GuiH)); // enableScissor (AbstractSelectionList.java:245-252): x = getRowLeft
	for (int32 I = 0; I < RowCount(); ++I)
	{
		const int32 Top = RowTop(I);
		if (Top + 24 < ListY() || Top > Bottom) continue; // extractListItems (AbstractSelectionList.java:349-355)
		const bool bHovered = My >= ListY() && My < Bottom && Mx >= RowLeft() && Mx < RowLeft() + RowWidth() && My >= Top && My < Top + 24;
		const bool bSelected = I == Selected;
		// extractItem (:357-368): selected + keyboard focus -> -1, selected -> -8355712, hovered -> -8355712.
		if (bSelected || bHovered)
		{
			const int32 OutlineColor = bSelected ? (bKeyboardFocus ? -1 : -8355712) : -8355712;
			L.Fill(RowLeft(), Top, RowLeft() + RowWidth(), Top + 24, OutlineColor);              // extractSelection (:370-377)
			L.Fill(RowLeft() + 1, Top + 1, RowLeft() + RowWidth() - 1, Top + 23, -16777216);
		}
		const int32 CX = RowLeft() + 2, CY = Top + 2; // getContentX / getContentY (AbstractSelectionList.java:470-500)
		const FPreset& P = PresetTable()[I];
		L.Sprite(TEXT("container/slot"), CX + 1, CY + 1, 18, 18);                       // Entry.blitSlot (:315-318): slot bg at (x + 1, y + 1)
		const int32 ItemId = MCFG_ItemId(P.Icon);
		if (ItemId != 0) L.Item(ItemId, CX + 2, CY + 2);                                // fakeItem at (x + 2, y + 2) (:317); air is empty
		// Entry.getName (:285-290): translatable(key.identifier().toLanguageKey("flat_world_preset")) = flat_world_preset.minecraft.<key>
		const FMCRichText Name = MCPlainText(MCLang(*FString::Printf(TEXT("flat_world_preset.minecraft.%s"), *P.Key)));
		L.String(Name, CX + 18 + 5, CY + 6, -1);                                        // :294: (getContentX + 18 + 5, getContentY + 6)
	}
	L.Unclip();
	L.Texture(TEXT("textures/gui/header_separator.png"), 0, ListY() - 2, 0, 0, GuiW, 2, 32, 2);  // extractListSeparators (AbstractSelectionList.java:225-227)
	L.Texture(TEXT("textures/gui/footer_separator.png"), 0, Bottom, 0, 0, GuiW, 2, 32, 2);
	if (MaxScroll() > 0)
	{
		L.Sprite(TEXT("widget/scroller_background"), ScrollBarX(), ListY(), 6, ListH()); // extractScrollbar (AbstractScrollArea.java:115-140)
		L.Sprite(TEXT("widget/scroller"), ScrollBarX(), ScrollBarY(), 6, ScrollerHeight());
	}
	// The title and labels (:227-229): title centeredText at (width/2, 8, -1); shareText/listText at (51, 30 / 68, -6250336).
	const FMCRichText Title = MCPlainText(MCLang(TEXT("createWorld.customize.presets.title")));
	L.Centered(Title, GuiW / 2, 8, -1);
	const FMCRichText Share = MCPlainText(MCLang(TEXT("createWorld.customize.presets.share")));
	L.String(Share, 51, 30, -6250336);
	const FMCRichText List = MCPlainText(MCLang(TEXT("createWorld.customize.presets.list")));
	L.String(List, 51, 68, -6250336);
	// The two buttons (:194-203): select at (width/2 - 155, height - 28, 150, 20), cancel at (width/2 + 5, height - 28, 150, 20).
	FMCButton Sel; Sel.Text = MCPlainText(MCLang(TEXT("createWorld.customize.presets.select"))); Sel.X = GuiW / 2 - 155; Sel.Y = GuiH - 28; Sel.W = 150; Sel.H = 20; Sel.Id = 0; Sel.bActive = SelectActive(); // :194-198, active = updateButtonValidity (:233-235)
	FMCButton Can; Can.Text = MCPlainText(MCLang(TEXT("gui.cancel"))); Can.X = GuiW / 2 + 5; Can.Y = GuiH - 28; Can.W = 150; Can.H = 20; Can.Id = 1;
	Sel.Draw(L, Mx, My, NowMs);
	Can.Draw(L, Mx, My, NowMs);
	// The export box last, on top (:230-231): export.draw again over the widget pass.
	Export.bFocused = bEditFocus;
	Export.Draw(L, NowMs);
}

FMCFlatPresetScreen::EAction FMCFlatPresetScreen::Click(int32 Mx, int32 My)
{
	bScrolling = MaxScroll() > 0 && Mx >= ScrollBarX() && Mx <= ScrollBarX() + 6 && My >= ListY() && My < ListBottom(); // AbstractScrollArea.java:70-77
	if (bScrolling) return EAction::None;
	// The export box takes the click when the point is in it (EditBox.java:406-413 onClick -> mouseClicked)
	if (Mx >= Export.X && My >= Export.Y && Mx < Export.X + Export.W && My < Export.Y + Export.H)
	{
		bEditFocus = true; bKeyboardFocus = false;
		Export.Click((double)Mx, false);
		return EAction::None;
	}
	bEditFocus = false;
	// Entry.mouseClicked (PresetFlatWorldScreen.java:299-306): the left button selects
	for (int32 I = 0; My >= ListY() && My < ListBottom() && I < RowCount(); ++I)
	{
		const int32 Top = RowTop(I);
		if (Mx >= RowLeft() && My >= Top && Mx < RowLeft() + RowWidth() && My < Top + 24)
		{
			bKeyboardFocus = true;
			SelectPreset(I);
			return EAction::None;
		}
	}
	// The two buttons (:194-203); select -> fromString(export.getValue(), settings), parent.setConfig, setScreen(parent) (:195-197)
	FMCButton Sel; Sel.Text = FMCRichText(); Sel.X = GuiW / 2 - 155; Sel.Y = GuiH - 28; Sel.W = 150; Sel.H = 20; Sel.Id = 0; Sel.bActive = SelectActive();
	FMCButton Can; Can.X = GuiW / 2 + 5; Can.Y = GuiH - 28; Can.W = 150; Can.H = 20; Can.Id = 1;
	if (Sel.Hit((double)Mx, (double)My)) return EAction::Select;
	if (Can.Hit((double)Mx, (double)My)) return EAction::Cancel;
	return EAction::None;
}

// keyPressed: Escape closes (:219-222, Screen.java:135-138); Tab moves the focus between the export box and the list (EditBox.java:285-357 /
// AbstractSelectionList.java:316-347). The list's keyPressed (:268-279): super, then isSelection && getSelected() != null -> select().
FMCFlatPresetScreen::EAction FMCFlatPresetScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Vk == 41) return EAction::Close; // Escape
	if (Vk == 9) { bEditFocus = !bEditFocus; bKeyboardFocus = !bEditFocus; return EAction::None; } // Tab: the focus moves between the box and the list
	if (bEditFocus) { Export.Key(Vk, bShift, bCtrl, Clipboard); return EAction::None; }
	const bool bUp = Vk == 82 || Vk == 1073741906, bDown = Vk == 81 || Vk == 1073741905; // isUp / isDown (InputWithModifiers.java:38-44)
	const bool bIsSelection = Vk == 40 || Vk == 44 || Vk == 88; // isSelection: keyboard SPACE / Enter / numpad Enter (AbstractSelectionList.java:330-344, KeyEvent.java:16-18)
	if (bIsSelection)
	{
		// PresetsList.keyPressed (:268-279): super.keyPressed then isSelection && getSelected() != null -> select()
		if (Selected >= 0) SelectPreset(Selected);
		return EAction::None;
	}
	if (!bUp && !bDown) return EAction::None;
	bKeyboardFocus = true;
	if (Selected < 0 || Selected >= RowCount()) Selected = bDown ? 0 : RowCount() - 1; // the first focus takes the first / last entry (ObjectSelectionList.java:36-42)
	else Selected = bDown ? Selected + 1 : Selected - 1;
	if (Selected >= RowCount() || Selected < 0) Selected = -1; // walking off the end clears the selection (:31-35)
	ScrollToSelected();
	return bDown ? EAction::SelectDown : EAction::SelectUp;
}

void FMCFlatPresetScreen::Char(TCHAR C)
{
	if (bEditFocus) Export.Char(C); // charTyped into the export box while it is focused (EditBox.java:369-383)
}