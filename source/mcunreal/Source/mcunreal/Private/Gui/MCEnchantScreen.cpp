// MCEnchantScreen.cpp — Q23. Vanilla cites (26.4 sources):
//   EnchantmentScreen.java  c264/net/minecraft/client/gui/screens/inventory/  (ES)
//   EnchantmentNames.java   same package                                       (EN)
//   EnchantmentOptionButton.java c264/net/minecraft/client/gui/components/inventory/ (EOB)
//   EnchantmentMenu.java    m264/net/minecraft/world/inventory/                (EM)
//   AbstractWidget.java / WidgetSprites.java / StringSplitter.java / GuiGraphicsExtractor.java c264/.../client/gui/
#include "Gui/MCEnchantScreen.h"
#include "HAL/PlatformTime.h" // FPlatformTime::Seconds — the clock seed of the per-open flip RNG (Q473 gap4)
#include "Gui/MCTooltip.h" // MCLang en_us table (Gui/MCTooltip.h:27)
#include "Net/MCTagStore.h" // GMCTags.Has — the curse tag of getFullname's colour (Enchantment.java:175)
#include "Gui/MCPortrait.h" // Q226: FMCPortrait::UpdateFixedPose + MCModels_Load / MCModel_Emit / mcm (Entity/MCModelDraw.h via it)

// java.util.Random LCG; RandomSource.create() wraps LegacyRandomSource (m264 RandomSource.java:14-25).
struct FMCJavaRandom
{
    uint64 State = 0;
    void SetSeed(int32 S) { State = ((uint64)(int64)S ^ 0x5DEECE66DLL) & 0xFFFFFFFFFFFFULL; } // setSeed: (seed ^ 0x5DEECE66D) & 48-bit mask
    int32 Next(int32 Bits) { State = (State * 0x5DEECE66DLL + 0xB) & 0xFFFFFFFFFFFFULL; return (int32)(State >> (48 - Bits)); } // next(bits)
    int32 NextInt(int32 Bound) // java.util.Random.nextInt(bound)
    {
        if ((Bound & -Bound) == Bound) return (int32)(((int64)Bound * (int64)Next(31)) >> 31); // power-of-two fast path
        int32 Bits, Val;
        do { Bits = Next(31); Val = Bits % Bound; } while (Bits - Val + (Bound - 1) < 0); // rejection, int % truncates toward zero
        return Val;
    }
};

// EN:18-81 — the 62 random words.
static const TCHAR* MCEncWords[] = {
    TEXT("the"), TEXT("elder"), TEXT("scrolls"), TEXT("klaatu"), TEXT("berata"), TEXT("niktu"), TEXT("xyzzy"),
    TEXT("bless"), TEXT("curse"), TEXT("light"), TEXT("darkness"), TEXT("fire"), TEXT("air"), TEXT("earth"),
    TEXT("water"), TEXT("hot"), TEXT("dry"), TEXT("cold"), TEXT("wet"), TEXT("ignite"), TEXT("snuff"),
    TEXT("embiggen"), TEXT("twist"), TEXT("shorten"), TEXT("stretch"), TEXT("fiddle"), TEXT("destroy"),
    TEXT("imbue"), TEXT("galvanize"), TEXT("enchant"), TEXT("free"), TEXT("limited"), TEXT("range"), TEXT("of"),
    TEXT("towards"), TEXT("inside"), TEXT("sphere"), TEXT("cube"), TEXT("self"), TEXT("other"), TEXT("ball"),
    TEXT("mental"), TEXT("physical"), TEXT("grow"), TEXT("shrink"), TEXT("demon"), TEXT("elemental"),
    TEXT("spirit"), TEXT("animal"), TEXT("creature"), TEXT("beast"), TEXT("humanoid"), TEXT("undead"),
    TEXT("fresh"), TEXT("stale"), TEXT("phnglui"), TEXT("mglwnafh"), TEXT("cthulhu"), TEXT("rlyeh"),
    TEXT("wgahnagl"), TEXT("fhtagn"), TEXT("baguette")
};

// ES:36 `random` = RandomSource.create() per screen: a fresh unique seed for every opened screen
// (RandomSource.java:14-16 create() -> RandomSupport.generateUniqueSeed). Q473 gap4: the file-static below
// is reseeded from the clock on every open — bFlipReseed is flagged on the closed->MC_SCR_ENCHANT edge in
// MCUnrealPlayerController.cpp's Tick and consumed at the top of FMCEnchantScreen::Tick. Only feeds the
// flipT do-while (ES:116-118).
static FMCJavaRandom GMCEnchantFlipRandom = []{ FMCJavaRandom R; R.SetSeed(0); return R; }();

void FMCEnchantScreen::Tick(bool bHasItem, int32 ItemHash)
{
    // tickBook (ES:111-144), called from containerTick (ES:88).
    if (bFlipReseed) { bFlipReseed = false; GMCEnchantFlipRandom.SetSeed((int32)(FPlatformTime::Seconds() * 1000.0)); } // ES:36 fresh seed per screen open; clock ms, (int) truncates, SetSeed masks to 48 bits (:16)
    const int32 Hash = bHasItem ? ItemHash : 0; // empty slot hashes as 0, matching `last` = ItemStack.EMPTY (ES:44)
    if (Hash != LastItemHash) // !ItemStack.matches(current, last) (ES:113)
    {
        LastItemHash = Hash; // ES:114
        do { FlipT += (float)(GMCEnchantFlipRandom.NextInt(4) - GMCEnchantFlipRandom.NextInt(4)); } // ES:117
        while (Flip <= FlipT + 1.0F && Flip >= FlipT - 1.0F); // ES:118
    }
    OFlip = Flip; OOpen = Open; // ES:121-122
    bool bShouldBeOpen = false;
    for (int32 i = 0; i < 3; ++i) { if (Costs[i] != 0) { bShouldBeOpen = true; break; } } // ES:125-130
    Open += bShouldBeOpen ? 0.2F : -0.2F; // ES:132-136
    Open = FMath::Clamp(Open, 0.0F, 1.0F); // ES:138 Math.clamp
    float Diff = (FlipT - Flip) * 0.4F; // ES:139
    Diff = FMath::Clamp(Diff, -0.2F, 0.2F); // ES:140-141 max = 0.2F
    FlipA += (Diff - FlipA) * 0.9F; // ES:142
    Flip += FlipA; // ES:143
}

// Q226: the enchanting-table book picture; one portrait texture + one BookModel instance, file-static (unity-unique names).
static FMCPortrait GMCEnchantBookPortrait;
static std::unique_ptr<mcm::Model> GMCEnchantBookModel; // BookModel on the exported "book#main" layer (MCEntityPoses.generated.cpp:3084-3106, 5442)
static uint32 GMCEnchantBookTick = 0;

UTexture2D* FMCEnchantScreen::DrawBook(int32 Left, int32 Top, int32 GuiScale, float Partial) const
{
    // extractBook (ES:100-109): open/flip lerped by the partial tick (ES:101-103 Mth.lerp), picture rect
    // (left+14, top+14)-(x0+38, y0+31) = 38x31 gui px (ES:104-107), graphics.book scale 40.0F (ES:108).
    const float OpenV = FMath::Lerp(OOpen, Open, Partial); // ES:102 Mth.lerp(a, oOpen, open)
    const float FlipV = FMath::Lerp(OFlip, Flip, Partial); // ES:103
    if (!GMCEnchantBookModel && MCModels_Load()) GMCEnchantBookModel = mcm::MakeModel("BookModel", "book#main"); // as MCSpecialBlocks' EmitItem (MCSpecialBlocks.cpp:313)
    if (!GMCEnchantBookModel) return nullptr;
    GMCEnchantBookPortrait.TexName = TEXT("mcenchbookport");
    // GuiBookModelRenderer.renderToTexture (GMR:20-31): ENTITY_IN_UI lighting (UpdateFixedPose puts it into GMCModelLight,
    // MCPortrait.cpp:57, Lighting.java:21-22,42 as GMR:20), lightCoords 15728880 full bright (GMR:31), page flips from
    // Mth.frac (GMR:28-29); State.forAnimation(0.0F, ...) -> openness = (Mth.sin(0 * 0.02) * 0.1 + 1.25) * open (BookModel.java:71-73).
    auto Frac = [](float V) { return V - FMath::FloorToFloat(V); }; // Mth.frac (GMR:28-29)
    const float PF1 = FMath::Clamp(Frac(FlipV + 0.25F) * 1.6F - 0.3F, 0.0F, 1.0F); // GMR:28
    const float PF2 = FMath::Clamp(Frac(FlipV + 0.75F) * 1.6F - 0.3F, 0.0F, 1.0F); // GMR:29
    // The PiP texture re-renders whenever the render state changed (PictureInPictureRenderer.prepare:39-50,
    // textureIsReadyToBlit false :113-115): open/flip animate every frame, so a paint counter re-rasterizes like vanilla.
    mcm::Model* BM = GMCEnchantBookModel.get();
    const float ZeroRot[3] = { 0, 0, 0 }; // no GuiEntityRenderer body rotation: GMR has none, its own rotations come in Emit
    // UpdateFixedPose outer (MCPortrait.cpp:52-54): T((X1-X0)*g/2, (Y1-Y0)*g/2, 0) * S(40g, 40g, -40g) * T(0, TranslateY, 0).
    // GMR getTranslateY = 17*g (GMR:35-37) vs the fixed (Y1-Y0)*g/2 = 15.5*g: the 1.5*g px gap is TranslateY in model units,
    // 1.5*g / (40*g) = 0.0375, gui-scale independent (S * T(0,t,0) = T(0, 40g*t, 0) * S).
    return GMCEnchantBookPortrait.UpdateFixedPose(Left + 14, Top + 14, Left + 52, Top + 45, 40.0F, 0.0375F,
        0.0, 0.0, (double)GuiScale, ++GMCEnchantBookTick, ZeroRot,
        [BM, OpenV, PF1, PF2](const FMCPose& OuterIn, const float*, FMCItemMeshes& Out)
        {
            FMCPose P = OuterIn;
            P.Deg(YP, 180.0); // GMR:21 poseStack.rotateDegrees(Axis.YP, 180.0F)
            P.Deg(XP, 25.0);  // GMR:22 rotateDegrees(Axis.XP, 25.0F)
            const double Closed = 1.0 - (double)OpenV;
            P.Translate(Closed * 0.2, Closed * 0.1, Closed * 0.25); // GMR:24 translate((1 - open) * 0.2F, ... * 0.1F, ... * 0.25F)
            P.Deg(YP, -Closed * 90.0 - 90.0); // GMR:25 rotateDegrees(Axis.YP, -(1.0F - open) * 90.0F - 90.0F)
            P.Deg(XP, 180.0);  // GMR:26 rotateDegrees(Axis.XP, 180.0F)
            const float Openness = 1.25F * OpenV; // State.forAnimation(0.0F, ...): sin(0 * 0.02) = 0 (BookModel.java:72)
            const float Sn = mcm::Mth::sin((double)Openness); // Mth.sin(openness), the page x offset (BookModel.java:64-67)
            BM->resetPose(); // Model.setupAnim base (BookModel.java:56)
            mcm::ModelPart* R = BM->root;
            R->getChild("left_lid")->yRot = (float)UE_PI + Openness;  // BookModel.java:58
            R->getChild("right_lid")->yRot = -Openness;               // BookModel.java:59
            mcm::ModelPart* Lp = R->getChild("left_pages"); Lp->yRot = Openness; Lp->x = Sn;   // BookModel.java:60,64
            mcm::ModelPart* Rp = R->getChild("right_pages"); Rp->yRot = -Openness; Rp->x = Sn; // BookModel.java:61,65
            mcm::ModelPart* Pg1 = R->getChild("flip_page1"); Pg1->yRot = Openness - Openness * 2.0F * PF1; Pg1->x = Sn; // BookModel.java:62,66
            mcm::ModelPart* Pg2 = R->getChild("flip_page2"); Pg2->yRot = Openness - Openness * 2.0F * PF2; Pg2->x = Sn; // BookModel.java:63,67
            FMCModelMesh& M = Out.FindOrAdd(TEXT("mob/enchantment/enchanting_table_book")); // the texture the world book uses (MCSpecialBlocks.cpp:120)
            MCModel_Emit(*R, P, FColor::White, 255, 0.0, M); // OverlayTexture.NO_OVERLAY (GMR:31)
            return true;
        });
}

int32 FMCEnchantScreen::ButtonAt(int32 Left, int32 Top, double MouseX, double MouseY) const
{
    // Buttons stacked vertically at (leftPos+60, topPos+14) (ES:74), 108x19 each (EOB:33-34, ES:68 19*3 tall).
    for (int32 i = 0; i < 3; ++i)
    {
        const int32 BX = Left + 60, BY = Top + 14 + i * 19;
        if (MouseX >= BX && MouseY >= BY && MouseX < BX + 108 && MouseY < BY + 19) return i; // areCoordinatesInRectangle (AbstractWidget.java:321-323)
    }
    return -1;
}

void FMCEnchantScreen::Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY) const
{
    // extractBackground (ES:93-98): table texture at (leftPos, topPos), 176x166 (imageWidth/Height defaults,
    // AbstractContainerScreen.java:57-58,92) from a 256x256 texture (ES:95). The screen-wide gradient of
    // super.extractBackground (Screen.java:502-504 fillGradient(0,0,width,height,...)) needs screen size, not here.
    L.Texture(TEXT("textures/gui/container/enchanting_table.png"), Left, Top, 0, 0, 176, 166, 256, 256);
    // extractBook (ES:100-109) is the 3D BookModel picture, drawn by FMCEnchantScreen::DrawBook below (Q226);
    // Open/Flip/OOpen/OFlip are exposed on the struct, lerped with the partial tick there (ES:101-103).
    // Names RNG reseeded from the menu seed every frame (ES:97 initSeed(getEnchantmentSeed())), consumed in button order.
    FMCJavaRandom Names;
    Names.SetSeed(Seed);
    const int32 Hovered = ButtonAt(Left, Top, MouseX, MouseY);
    for (int32 i = 0; i < 3; ++i)
    {
        const int32 BX = Left + 60, BY = Top + 14 + i * 19; // ES:74; HEIGHT 19 (EOB:34)
        const bool bActive = CanPress(i);
        const bool bHover = Hovered == i; // isHighlighted = isHovered for mouse input (AbstractWidget.java:60-64, 223-229)
        // Slot sprite (EOB:60): WidgetSprites.get(active, highlighted) (WidgetSprites.java:22-28); 3-arg ctor sets
        // disabledFocused = disabled (WidgetSprites.java:19), so !active draws disabled regardless of hover.
        const TCHAR* Spr = bActive
            ? (bHover ? TEXT("container/enchanting_table/enchantment_slot_highlighted") : TEXT("container/enchanting_table/enchantment_slot")) // EOB:18-21
            : TEXT("container/enchanting_table/enchantment_slot_disabled"); // EOB:17
        L.Sprite(Spr, BX, BY, 108, 19); // WIDTH 108, HEIGHT 19 (EOB:33-34)
        if (Costs[i] != 0) // EOB:62
        {
            // Level sprite (EOB:70-72) at (x+1, y), 16x16 (LEVEL_IMAGE_SIZE EOB:44; ids EOB:23-32).
            L.Sprite(bActive ? *FString::Printf(TEXT("container/enchanting_table/level_%d"), i + 1)
                             : *FString::Printf(TEXT("container/enchanting_table/level_%d_disabled"), i + 1), BX + 1, BY, 16, 16);
            const int32 TextX = BX + 20, TextY = BY + 2; // TEXT_X_OFFSET/TEXT_Y_OFFSET (EOB:35-36, 65-66)
            const FString CostText = FString::FromInt(Costs[i]); // EOB:67
            const int32 TextWidth = 86 - L.WidthOf(MCPlainText(CostText)); // EOB:68, TEXT_WIDTH 86 (EOB:37)
            // Random name (EN:90-103): wordCount = nextInt(2)+3 words joined by spaces, each words[nextInt(62)]
            // (Util.getRandom array overload, m264 Util.java:733-735; 62 words EN:18-81).
            FString Name;
            const int32 WordCount = Names.NextInt(2) + 3; // EN:92
            for (int32 w = 0; w < WordCount; ++w)
            {
                if (w != 0) Name += TEXT(" "); // EN:96-98
                Name += MCEncWords[Names.NextInt(UE_ARRAY_COUNT(MCEncWords))]; // EN:99
            }
            // headByWidth (EN:102): char-level truncation to TextWidth (StringSplitter.java:84-112 with
            // WidthLimitedCharSink :451-476 — keep prefix while accumulated width <= maxWidth). Longest fitting prefix:
            int32 Keep = 0;
            for (int32 Len = Name.Len(); Len >= 0; --Len)
            {
                FMCRichText Probe;
                FMCTextRun R;
                R.Text = Name.Left(Len); R.Font = 1; // ALT_FONT "minecraft:alt" (EN:14-15)
                Probe.Add(R);
                if (L.WidthOf(Probe) <= TextWidth) { Keep = Len; break; }
            }
            FMCRichText Msg;
            FMCTextRun Run;
            Run.Text = Name.Left(Keep); Run.Font = 1;
            Msg.Add(Run);
            // textWithWordWrap(..., dropShadow=false) (EOB:73; GuiGraphicsExtractor.java:320-327). The name already
            // fits TextWidth after headByWidth, so font.split yields one line.
            const int32 Col = bActive ? (bHover ? -128 : -9937334) : -13357275; // ACTIVE_HOVERED/ACTIVE/NOT_ACTIVE (EOB:41,39,43,73)
            L.String(Msg, TextX, TextY, Col, false);
            // Cost text (EOB:74) at (leftPosText+textWidth, topPosText+7); graphics.text 5-arg -> dropShadow true
            // (GuiGraphicsExtractor.java:275-277). ACTIVE_XP/NOT_ACTIVE_XP colours (EOB:42,40).
            L.String(MCPlainText(CostText), TextX + TextWidth, TextY + 7, bActive ? -8323296 : -12550384);
        }
    }
}

void FMCEnchantScreen::Tooltip(int32 Button, TFunctionRef<FString(int32 EnchantId, int32 Level)> Name, TArray<FMCRichText>& Out) const
{
    // getClue (ES:156-164) + getTooltip (ES:166-198). Colours: WHITE 16777215, GRAY 11184810, RED 16733525
    // (m264 TextColor.java:34,29,33; withStyle sites ES:162,176,185,193).
    const int32 i = Button;
    const bool bHasClue = Clue[i] != -1 && Costs[i] > 0 && ClueLevel[i] >= 0; // getClue null test (ES:160)
    if (!bHasClue) // clue == null -> Tooltip.create(CommonComponents.EMPTY) (ES:150): splits into no lines (StringSplitter.java:231-237), so nothing is drawn (GuiGraphicsExtractor.java:1227)
    {
        Out.Reset();
        return;
    }
    FMCRichText ClueLine;
    if (bHasClue)
    {
        // ES:161-162: translatable("container.enchant.clue", getFullname(...)).withStyle(WHITE). The WHITE lands on the
        // root; the fullname child carries getFullname's own style (Enchantment.java:175-179 mergeStyles: curse -> RED
        // else GRAY), which children inherit — so the name run is GRAY/RED and the template around it stays WHITE.
        const FString ClueText = MCLang(TEXT("container.enchant.clue")); // "%s . . . ?" (Generated/MCLang.generated.h:3401)
        FString EnchName = Name(Clue[i], ClueLevel[i]); // Enchantment.getFullname(holder, level) (ES:161); moved into RName.Text below
        const int32 Pct = ClueText.Find(TEXT("%s"), ESearchCase::CaseSensitive);
        const bool bCurse = GMCTags.Has(TEXT("minecraft:enchantment"), TEXT("minecraft:curse"), Clue[i]); // Enchantment.java:175 is(EnchantmentTags.CURSE), as MCItemTooltip.cpp:257
        const int32 NameColor = bCurse ? 16733525 : 11184810; // ChatFormatting.RED / GRAY (Enchantment.java:176,178)
        FMCTextRun RPre;
        RPre.Text = Pct == INDEX_NONE ? ClueText : ClueText.Left(Pct);
        RPre.Color = 16777215; // ChatFormatting.WHITE (ES:162)
        RPre.bHasColor = true;
        ClueLine.Add(RPre);
        if (Pct != INDEX_NONE)
        {
            FMCTextRun RName;
            RName.Text = MoveTemp(EnchName);
            RName.Color = NameColor;
            RName.bHasColor = true;
            ClueLine.Add(RName);
            FMCTextRun RPost;
            RPost.Text = ClueText.Mid(Pct + 2); // the text after "%s"
            RPost.Color = 16777215; // ChatFormatting.WHITE (ES:162)
            RPost.bHasColor = true;
            ClueLine.Add(RPost);
        }
    }
    if (bCreative) // hasInfiniteMaterials -> Tooltip.create(clue, null) (ES:167-169): clue only
    {
        Out.Reset();
        Out.Add(ClueLine);
        return;
    }
    const int32 Gold = Lapis;      // menu.getGoldCount() (ES:171; EM:202-205)
    const int32 LapisCost = i + 1; // ES:172
    const int32 Cost = Costs[i];   // ES:173
    FMCRichText CostLines[2];
    int32 NumCostLines = 0;
    if (PlayerLevel < Cost) // ES:175
    {
        FString S = MCLang(TEXT("container.enchant.level.requirement")); // "Level Requirement: %s" (MCLang.generated.h:3406)
        S.ReplaceInline(TEXT("%s"), *FString::FromInt(Cost)); // ES:176
        FMCTextRun R;
        R.Text = MoveTemp(S);
        R.Color = 16733525; // ChatFormatting.RED (ES:176)
        R.bHasColor = true;
        CostLines[NumCostLines++].Add(R);
    }
    else
    {
        // Lapis cost (ES:178-185): GRAY when gold >= lapisCost else RED.
        FString S = LapisCost == 1 ? MCLang(TEXT("container.enchant.lapis.one")) : MCLang(TEXT("container.enchant.lapis.many")); // ES:179-183
        if (LapisCost != 1) S.ReplaceInline(TEXT("%s"), *FString::FromInt(LapisCost)); // ES:182
        FMCTextRun R;
        R.Text = MoveTemp(S);
        R.Color = Gold >= LapisCost ? 11184810 : 16733525; // ES:185
        R.bHasColor = true;
        CostLines[NumCostLines++].Add(R);
        // Level cost (ES:186-193): GRAY.
        FString S2 = LapisCost == 1 ? MCLang(TEXT("container.enchant.level.one")) : MCLang(TEXT("container.enchant.level.many")); // ES:187-191
        if (LapisCost != 1) S2.ReplaceInline(TEXT("%s"), *FString::FromInt(LapisCost)); // ES:190
        FMCTextRun R2;
        R2.Text = MoveTemp(S2);
        R2.Color = 11184810; // ChatFormatting.GRAY (ES:193)
        R2.bHasColor = true;
        CostLines[NumCostLines++].Add(R2);
    }
    // joinLines(clue, EMPTY, costText) (ES:196-197): clue line, blank line, then the cost line(s).
    Out.Reset();
    Out.Add(ClueLine);
    Out.Add(FMCRichText()); // CommonComponents.EMPTY (ES:197)
    for (int32 k = 0; k < NumCostLines; ++k) Out.Add(CostLines[k]);
}