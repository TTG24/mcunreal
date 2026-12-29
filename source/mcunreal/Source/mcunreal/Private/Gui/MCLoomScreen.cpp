// MCLoomScreen.cpp — Q38. Cites in the header: LS LoomScreen.java, ACS AbstractContainerScreen.java,
// ASA AbstractScrollArea.java, SL ScrollableLayout.java, IRB IconRadioButton.java, WS WidgetSprites.java,
// GL GridLayout.java, LM LoomMenu.java, CC CommonColors.java (26.4 sources).
#include "Gui/MCLoomScreen.h"
#include "Net/MCRegistryData.h"
#include "Net/MCServerPacks.h" // MCPackWorldTexture
#include "Net/MCPackAtlas.h" // MCPacks_Version
#include "Gui/MCScreen.h"      // GMCScr.LastGuiW/H tooltip clamps, MCScreen_GetSlot dye slot (same pattern as MCMerchantScreen.cpp:2)
#include "Gui/MCGuiDraw.h"     // MCGui_Split — Tooltip.splitTooltip (Tooltip.java:148-150)
#include "Gui/MCTooltip.h"     // MCLang — Component.translatable lookup (LS:171)
#include "Gui/MCTooltipBox.h"  // MCTooltip_Draw (Q87)
#include "Generated/MCItemIcons.generated.h" // MCItemIcons::GItemNames dye item names (LS:170-171 dye colour name)
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Render/MCTextureUtil.h" // MCDecodePngToBGRA
#include "Gui/MCPortrait.h"      // Q320: FMCPortrait::UpdateFixedPose + MCModels_Load / MCModel_Emit / GMCDye / mcm (Entity/MCModelDraw.h via it) for the 3D banner flag (LS:118)

// Q320 entry 5: the loom's 3D banner flag. LoomScreen.init bakes BannerFlagModel(STANDING_BANNER_FLAG) (LS:78-79);
// extractBackground draws it with graphics.bannerPattern(flag, baseColor, resultBannerPatterns, x0, y0, x0+20, y0+40)
// (LS:114-118) -> GuiBannerResultRenderer.renderToTexture (GBR:25-41) on the PictureInPicture ortho path that
// FMCPortrait::UpdateFixedPose ports (MCPortrait.h:31-37). One portrait texture + one flag layer instance, file-static.
static FMCPortrait GMCscrLoomFlagPortrait;
static TUniquePtr<mcm::ModelPart> GMCscrLoomFlagPart;
static uint32 GMCscrLoomFlagTick = 0;

// BannerPatternLayers wire order (the pattern registry); same table as MCItemTooltip.cpp:454-463.
static const TCHAR* GMCscrLoomPatternNames[] = {
    TEXT("base"), TEXT("square_bottom_left"), TEXT("square_bottom_right"), TEXT("square_top_left"), TEXT("square_top_right"),
    TEXT("stripe_bottom"), TEXT("stripe_top"), TEXT("stripe_left"), TEXT("stripe_right"), TEXT("stripe_center"),
    TEXT("stripe_middle"), TEXT("stripe_downright"), TEXT("stripe_downleft"), TEXT("small_stripes"), TEXT("cross"),
    TEXT("straight_cross"), TEXT("triangle_bottom"), TEXT("triangle_top"), TEXT("triangles_bottom"), TEXT("triangles_top"),
    TEXT("diagonal_left"), TEXT("diagonal_up_right"), TEXT("diagonal_up_left"), TEXT("diagonal_right"), TEXT("circle"),
    TEXT("rhombus"), TEXT("half_vertical"), TEXT("half_horizontal"), TEXT("half_vertical_right"), TEXT("half_horizontal_bottom"),
    TEXT("border"), TEXT("gradient"), TEXT("gradient_up"), TEXT("bricks"), TEXT("curly_border"), TEXT("globe"),
    TEXT("creeper"), TEXT("skull"), TEXT("flower"), TEXT("mojang"), TEXT("piglin"), TEXT("flow"), TEXT("guster"),
};

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // MCConnection.cpp
static FString GMCscrLoomPatternName(int32 Id) // the server's registry order; the table only while it is unknown
{
    FString N = MCEntity_RegistryName(TEXT("minecraft:banner_pattern"), Id); if (N.RemoveFromStart(TEXT("minecraft:")) || !N.IsEmpty()) return N;
    return Id >= 0 && Id < (int32)UE_ARRAY_COUNT(GMCscrLoomPatternNames) ? FString(GMCscrLoomPatternNames[Id]) : FString();
}

// The button icon: textures/entity/banner/<asset>.png as a run-time GUI picture.
static FString GMCscrLoomIcon(const FString& Asset)
{
    static TMap<FString, FString> Made; static int32 Version = -1; if (const int32 Now = MCReg_Version() * 1000 + MCPacks_Version(); Version != Now) { Version = Now; Made.Reset(); } if (const FString* F = Made.Find(Asset)) return *F; // Asset = the pattern's name
    FString& Name = Made.Add(Asset); TArray<uint8> Png, B; int32 W = 0, H = 0; const FString Tex = MCReg_PatternTexture(Asset, TEXT("banner"));
    if (const FMCGPackTexture* T = MCPackWorldTexture(TEXT("mob/") + Tex)) { W = T->W; H = T->H; B = T->BGRA; }
    else if (!FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mob") / Tex + TEXT(".png"))) || !MCDecodePngToBGRA(Png, W, H, B)) return Name;
    TArray<FColor> Px; Px.SetNumUninitialized(W * H); for (int32 i = 0; i < W * H; ++i) Px[i] = FColor(B[i * 4 + 2], B[i * 4 + 1], B[i * 4], B[i * 4 + 3]);
    Name = TEXT("mcloomicon_") + Asset.Replace(TEXT(":"), TEXT("_")).Replace(TEXT("/"), TEXT("_")); MCGui_SetPicture(Name, W, H, Px); return Name;
}

// DyeColor ordinal by name (DyeColor.java:23-38); same table as MCSpecialBlocks.cpp:67 DyeOf. Non-static: the
// loom wiring in MCScreenWidget.cpp declares it (unity build, MCLoomScreen.cpp merges first).
int32 GMCscrLoomDyeOf(const FString& Name)
{
    static const TCHAR* C[16] = { TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"), TEXT("pink"), TEXT("gray"), TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"), TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black") };
    for (int32 i = 0; i < 16; ++i) if (Name == C[i]) return i;
    return -1;
}

static void GMCscrLoomResetFlag(mcm::ModelPart* P) { P->resetPose(); for (auto& C : P->Children) GMCscrLoomResetFlag(C.get()); } // the pose reset of MCSpecialBlocks.cpp:78 Reset

// Rasterizes the standing flag into GMCscrLoomFlagPortrait and returns its texture; the caller MakeBoxes it at
// (Left+141, Top+8), 20x40 gui px (LS:116-118). Patterns = the result banner's banner_layer entries (pattern wire
// index, DyeColor ordinal) (LS:129 getOrDefault(BANNER_PATTERNS, EMPTY)); BaseDye = BannerItem.getColor ordinal
// (LS:115), < 0 draws white. Non-static: MCScreenWidget.cpp declares it.
UTexture2D* GMCscrLoomBannerFlag(int32 Left, int32 Top, int32 GuiScale, const TArray<TPair<int32, int32>>& Patterns, int32 BaseDye)
{
    if (!GMCscrLoomFlagPart && MCModels_Load())
    {
        auto It = mcm::Layers().find("standing_banner#flag"); // ModelLayers.STANDING_BANNER_FLAG (LS:79; ModelLayers.java:27 -> LayerDefinitions.java:271 createFlagLayer(true))
        if (It != mcm::Layers().end()) GMCscrLoomFlagPart = MakeUnique<mcm::ModelPart>(It->second); // as MCSpecialBlocks.cpp:76 Part()
    }
    if (!GMCscrLoomFlagPart) return nullptr;
    GMCscrLoomFlagPortrait.TexName = TEXT("mcloomflagport");
    // Vanilla re-renders the picture every frame (PictureInPictureRenderer.java:113-115 textureIsReadyToBlit false),
    // so the tick always changes (cf. the enchanting book, MCEnchantScreen.cpp:85-86,93).
    const float ZeroRot[3] = { 0, 0, 0 }; // no body rotation: GBR:28 submitModel has none
    // UpdateFixedPose outer (MCPortrait.cpp:52-54): T((X1-X0)*g/2, (Y1-Y0)*g/2, 0) * S(16g, 16g, -16g) * T(0, TranslateY, 0).
    // Size 16 = GuiBannerResultRenderState.scale() (GuiBannerResultRenderState.java:34-36). PiP getTranslateY = height = 40g
    // (PictureInPictureRenderer.java:117-119) vs the fixed (Y1-Y0)*g/2 = 20g: the 20g px gap is TranslateY in model units,
    // 20g / (16g) = 1.25, gui-scale independent.
    return GMCscrLoomFlagPortrait.UpdateFixedPose(Left + 141, Top + 8, Left + 161, Top + 48, 16.0F, 1.25F,
        0.0F, 0.0F, (double)GuiScale, ++GMCscrLoomFlagTick, ZeroRot,
        [&Patterns, BaseDye](const FMCPose& OuterIn, const float*, FMCItemMeshes& Out)
        {
            FMCPose P = OuterIn;
            P.Translate(0.0, 0.25, 0.0); // GBR:27 poseStack.translate(0.0F, 0.25F, 0.0F)
            mcm::ModelPart* Flag = GMCscrLoomFlagPart.Get();
            GMCscrLoomResetFlag(Flag);
            Flag->getChild("flag")->xRot = -0.0025f * UE_PI; // BannerFlagModel.setupAnim at phase 0 (BannerFlagModel.java:32-35; GBR:28 passes phase 0.0F)
            FMCModelMesh& MB = Out.FindOrAdd(TEXT("mob/banner/banner_base"));
            MCModel_Emit(*Flag, P, FColor::White, 255, 0.0, MB); // GBR:28 submitModel, Sheets.BANNER_BASE (Sheets.java:57), light 15728880 full bright
            FMCModelMesh& MBase = Out.FindOrAdd(TEXT("mob/banner/base"));
            MCModel_Emit(*Flag, P, GMCDye[FMath::Max(0, BaseDye)], 255, 0.0015, MBase); // BR:203-213 order(1), Sheets.BANNER_PATTERN_BASE (Sheets.java:60), tinted baseColor; lift as MCSpecialBlocks.cpp:247
            for (int32 i = 0; i < Patterns.Num() && i < 16; ++i) // BR:215-219: min(16, layers.size())
            {
                const int32 Pat = Patterns[i].Key, Dye = Patterns[i].Value;
                const FString PatName = GMCscrLoomPatternName(Pat); if (PatName.IsEmpty()) continue;
                const FString Tex = MCReg_PatternTexture(PatName, TEXT("banner")); // Sheets.getBannerSprite asset id (Sheets.java:132-134)
                if (!MCReg_HasTexture(Tex)) continue; // as the world banner, MCSpecialBlocks.cpp:250
                // BR:215-219 order(maskIndex+2)
                // gradients translucent ("|t") as there.
                MCModel_Emit(*Flag, P, GMCDye[FMath::Max(0, Dye)], 255, 0.0015 * (i + 2),
                    Out.FindOrAdd(TEXT("mob/") + Tex + (PatName.Contains(TEXT("gradient")) ? TEXT("|t") : TEXT(""))));
            }
            return true;
        });
}

// Area geometry: position (leftPos+60, topPos+13) (LS:89,197); height clamped to [56,56] = 56 (LS:198-199; SL:100);
// width = max(content width, 56) + scrollbar reserve (spacing 3 + width 12) (SL:95-99; LS:192-193).
// Content = GridLayout of 14x14 buttons, 4 columns, row/column spacing 0 (LS:50-52,163-179; GL:13-14).
// Content height = rows*14 (GL:88); max scroll = max(0, contentHeight - 56) (ASA:83-85).
void FMCLoomScreen::Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY) const
{
    const int32 Count = PatternSprites.Num();
    const int32 Rows = (Count + 3) / 4; // 4 columns (LS:50,164)
    const int32 AreaW = FMath::Max(FMath::Min(Count, 4) * 14, 56) + 3 + 12; // SL:95-99; LS:192-193
    const int32 AreaX = Left + 60, AreaY = Top + 13; // LS:89,197 (repositionElements + createScrollableLayout)
    const int32 Max = FMath::Max(0, Rows * 14 - 56); // ASA:83-85 with content height rows*14 (GL:88)
    // Screen.extractBackground draws the in-game fillGradient(0, 0, width, height, -1072689136, -804253680)
    // (Screen.java:501-503); it needs the screen size, not a struct field, so it is left to the caller as in the anvil card.
    // Labels (title at titleLabelY = 6-2 = 4, LS:72; "container.inventory" at imageHeight-94, ACS:102-105,260-263) are
    // screen-frame widgets with no struct field, as in the anvil card.
    L.Texture(TEXT("textures/gui/container/loom.png"), Left, Top, 0, 0, 176, 166, 256, 256); // LS:95-97; 176x166 = ACS defaults (ACS:57-58,91-92)
    if (!bBannerFilled) L.Sprite(TEXT("container/slot/banner"), Left + 13, Top + 26, 16, 16); // LS:102-104; slot (13,26) LM:64
    if (!bDyeFilled) L.Sprite(TEXT("container/slot/dye"), Left + 33, Top + 26, 16, 16); // LS:106-108; slot (33,26) LM:70
    if (!bPatternFilled) L.Sprite(TEXT("container/slot/banner_pattern"), Left + 23, Top + 45, 16, 16); // LS:110-112; slot (23,45) LM:76
    // Banner preview (LS:114-118): drawn when the result slot holds the banner (resultBannerPatterns != null
    // needs a non-empty result stack, LS:125-130) and the banner is under 6 layers (!hasMaxPatterns, LS:136-139).
    // Q320 entry 5: the preview is the 3D BannerFlagModel of graphics.bannerPattern (LS:118) — GMCscrLoomBannerFlag
    // above rasterizes it and the caller (MCScreenWidget.cpp MC_SCR_LOOM) MakeBoxes it over the painted GUI, like
    // the smithing armour stand portrait. bShowPreview carries the LS:114 gate (set by the caller from the wire
    // banner_layer component); only the error sprite stays here.
    if (bHasMaxPatterns)
        L.Sprite(TEXT("container/loom/error"), Left + 138, Top + 52, 26, 26); // LS:119-121; resultSlot (143,57) minus 5 (LM:82), sprite 26x26 (LS:120)
    // Widget pass: the container draws its children, then the scrollbar (SL:184-195). Child y = areaY - (int)scrollAmount
    // (yAlignment 0, SL:263-272); only children intersecting the area are drawn (SL:188).
    L.Clip(AreaX, AreaY, AreaX + AreaW, AreaY + 56); // SL:185 enableScissor(getX(), getY(), getX()+width, getY()+height); height 56 (LS:198-199)
    int32 Hovered = -1; // hovered pattern button for the tooltip (IRB:68-74 extractTooltipForNextRenderPass sets the tooltip while hovered)
    for (int32 i = 0; i < Count; ++i)
    {
        const int32 BX = AreaX + (i % 4) * 14, BY = AreaY - (int32)ScrollAmount + (i / 4) * 14; // grid cell, spacing 0 (GL:58-66; LS:172-173 button 14x14)
        if (BY + 14 < AreaY || BY > AreaY + 56) continue; // child visibility filter (SL:188)
        const bool bHover = MouseX >= BX && MouseY >= BY && MouseX < BX + 14 && MouseY < BY + 14 && MouseY >= AreaY && MouseY < AreaY + 56; // areCoordinatesInRectangle (AW:321-323); isHighlighted = isHovered for mouse input (AW:223-228)
        if (bHover) { Hovered = i; MCGui_RequestCursor(EMCCursor::PointingHand); } // handleCursor (AW:77-81 via AB:34): IconRadioButton is a Button, always active -> hand when hovered (LS:172-178).
        // WidgetSprites(pattern_selected, pattern, pattern_selected, pattern_highlighted).get(selected, highlighted) (LS:38-43; WS:18-24):
        // selected -> pattern_selected either way; else hovered -> pattern_highlighted; else pattern.
        const FString Spr = SelectedIndex == i ? TEXT("container/loom/pattern_selected")
            : (bHover ? TEXT("container/loom/pattern_highlighted") : TEXT("container/loom/pattern"));
        L.Sprite(Spr, BX, BY, 14, 14); // blitSprite at the button rect (IRB:51-54)
        L.Fill(BX + 4, BY + 2, BX + 9, BY + 12, -12103854); // translate(posX+4, posY+2) then fill(0,0,5,10, gray) (IRB:100-109); gray = TEXTURE_TINT_COLORS 8th value (CC:22-39; BannerRenderer.java:50)
        if (const FString Icon = GMCscrLoomIcon(PatternSprites[i].RightChop(14)); !Icon.IsEmpty()) // after "entity/banner/"
        {
            L.Texture(Icon, BX + 4, BY + 2, 0, 1, 5, 10, 64, 64); FMCGuiOp& O = L.Ops.Last(); O.UW = 21; O.VH = 40;
        } // 64px sprite, region u0..u0+21px, v0+1px..v0+40px (IRB:94-106,110)
    }
    L.Unclip(); // SL:193 disableScissor, before the scrollbar (SL:194)
    // extractScrollbar (ASA:115-134): scroller 12x15 (scrollbarMinHeight, not resizing: ASA:99-103; LS:192),
    // scrollBarX = getRight() - 12 (ASA:105-107); scrollBarY with Java int arithmetic (ASA:109-113).
    const int32 BarX = AreaX + AreaW - 12;
    // isOverScrollbar: x in [scrollBarX, scrollBarX + scrollbarWidth], y in [getY(), getBottom()) (ASA:75-77).
    const bool bOverBar = MouseX >= BarX && MouseX <= BarX + 12 && MouseY >= AreaY && MouseY < AreaY + 56;
    if (Max > 0)
    {
        const int32 BarY = FMath::Max(AreaY, (int32)ScrollAmount * (56 - 15) / Max + AreaY); // ASA:110-112; (int) cast truncates, int division truncates
        L.Sprite(TEXT("container/loom/scroller"), BarX, BarY, 12, 15); // ASA:127-129; sprite LS:48,192
        if (bOverBar) MCGui_RequestCursor(bScrolling ? EMCCursor::ResizeNS : EMCCursor::PointingHand); // extractScrollbar (ASA:130-132): resize NS while dragging, else hand.
    }
    else
    {
        L.Sprite(TEXT("container/loom/scroller_disabled"), BarX, AreaY, 12, 15); // disabled sprite non-null (LS:192); ASA:119-121; sprite LS:49
        if (bOverBar) MCGui_RequestCursor(EMCCursor::NotAllowed); // extractScrollbar (ASA:119-124): not scrollable -> not allowed over the scroller.
    }
    HoveredPattern = Hovered;
}

// Drawn by the caller after the 3D flag, which is painted over the list above.
void FMCLoomScreen::DrawTooltip(FMCGuiList& L, int32 MouseX, int32 MouseY) const
{
    const int32 Hovered = PatternSprites.IsValidIndex(HoveredPattern) ? HoveredPattern : -1;
    // Tooltip of the hovered pattern button (IRB:68-74; message LS:171,177 Tooltip.create(message)):
    // translatable(pattern translationKey + "." + dye colour name). translationKey = "block.minecraft.banner.<asset>"
    // (BannerPatternLayers.Layer.description, as ported at MCItemTooltip.cpp:792); the asset is the sprite id minus
    // the "entity/banner/" prefix (Sheets.getBannerSprite uses assetId, Sheets.java:132-134). The dye DYE component
    // (DyeColor enum varint) is not captured by the wire parse (MCConnection.cpp:1851 MC_COMP_VARINT), so the colour
    // name comes from the dye item name "<color>_dye" (DyeColor.java:23-38 names match the dye items); default white
    // (LS:170 getOrDefault(DYE, WHITE)). Drawn last like the screen tooltip pass (IRB:73 super call).
    if (Hovered >= 0)
    {
        FString Asset = PatternSprites[Hovered];
        Asset.ReplaceInline(TEXT("entity/banner/"), TEXT("")); // "entity/banner/<asset>" -> <asset> (Sheets.java:132-134)
        FString DyeName = TEXT("white"); // LS:170 getOrDefault(DataComponents.DYE, DyeColor.WHITE)
        const FMCHudState::FSlot* LmDyeSlot = MCScreen_GetSlot(1); // LM:70 dye slot
        if (LmDyeSlot != nullptr && LmDyeSlot->Count > 0 && LmDyeSlot->ItemId >= 0 && LmDyeSlot->ItemId < (int32)MCItemIcons::GItemCount)
        {
            const FString ItemName(UTF8_TO_TCHAR(MCItemIcons::GItemNames[LmDyeSlot->ItemId]));
            if (ItemName.EndsWith(TEXT("_dye"))) DyeName = ItemName.LeftChop(4); // "<color>_dye" -> "<color>" (DyeColor.java:23-38)
        }
        TArray<FMCRichText> TipLines;
        MCGui_Split(MCPlainText(MCLang(*(MCReg_PatternKey(Asset) + TEXT(".") + DyeName))), 170, TipLines); // LS:171 message; Tooltip.splitTooltip (Tooltip.java:148-150), 170 as the merchant (MCMerchantScreen.cpp:187)
        MCTooltip_Draw(L, GMCScr.LastGuiW, GMCScr.LastGuiH, MouseX, MouseY, TipLines, FString(), TipLines.Num()); // single plain message: all lines are title lines (MCMerchantScreen.cpp:188 idiom)
    }
}

int32 FMCLoomScreen::Hit(int32 Left, int32 Top, int32 MouseX, int32 MouseY) const
{
    const int32 AreaX = Left + 60, AreaY = Top + 13; // LS:89,197
    for (int32 i = 0; i < PatternSprites.Num(); ++i)
    {
        const int32 BX = AreaX + (i % 4) * 14, BY = AreaY - (int32)ScrollAmount + (i / 4) * 14; // same cell math as Draw
        if (MouseX >= BX && MouseY >= BY && MouseX < BX + 14 && MouseY < BY + 14 && MouseY >= AreaY && MouseY < AreaY + 56) // areCoordinatesInRectangle (AW:321-323)
            return SelectedIndex == i ? -1 : i; // IRB:77-81 playDownSound only when !selected, and MCScr_MenuButton (MCScreen.cpp:1416) plays ui.loom.select_pattern for the returned code — a re-click of the selected pattern stays silent like Java; clickMenuButton (LM:125-133) would only resend a redundant packet with no visible effect (same fix as the stonecutter, MCStonecutterScreen.cpp:57)
    }
    return -1;
}

bool FMCLoomScreen::Scroll(double Delta)
{
    const int32 Max = FMath::Max(0, ((PatternSprites.Num() + 3) / 4) * 14 - 56); // ASA:83-85; content height rows*14 (GL:88)
    if (Max <= 0) return false; // mouseScrolled only acts when scrollable (ASA:28-35,87-89)
    ScrollAmount = FMath::Clamp(ScrollAmount - Delta * 14, 0.0, (double)Max); // setScrollAmount(scrollAmount - scrollY * scrollRate()) (ASA:30,66-68); rate 14 (LS:192)
    return true;
}

bool FMCLoomScreen::Drag(int32 Left, int32 Top, int32 MouseY, double DY)
{
    (void)Left; // mouseDragged reads only event.y() and dy (ASA:38-55)
    if (!bScrolling) return false; // only while the scrollbar press set scrolling (ASA:39,70-73)
    const int32 AreaY = Top + 13; // LS:197
    const int32 Max = FMath::Max(0, ((PatternSprites.Num() + 3) / 4) * 14 - 56); // ASA:83-85
    if (MouseY < AreaY) ScrollAmount = 0.0; // above the area -> top (ASA:40-41)
    else if (MouseY > AreaY + 56) ScrollAmount = (double)Max; // below the area -> bottom (ASA:42-43); height 56 (LS:198-199)
    else ScrollAmount += DY * ((double)FMath::Max(1, Max) / (double)FMath::Max(1, 56 - 15)); // yDragScale = max(1, maxScroll) / max(1, height - scrollerHeight) (ASA:45-48); scroller height 15 (ASA:99-103)
    ScrollAmount = FMath::Clamp(ScrollAmount, 0.0, (double)Max); // setScrollAmount clamps to [0, maxScrollAmount] (ASA:66-68)
    return true;
}