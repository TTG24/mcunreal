// MCGameRulesScreen.cpp — the game rules screen. Geometry and order from AbstractGameRulesScreen.java (AGRS),
// WorldCreationGameRulesScreen.java (WCS), InWorldGameRulesScreen.java (IWGS), AbstractSelectionList.java (ASL),
// AbstractScrollArea.java (ASA), HeaderAndFooterLayout.java (HFL), CycleButton.java (CB), AbstractCycleButton.java (ACB),
// LoadingDotsWidget.java (LDW), LoadingDotsText.java (LDT), EditBox.java (EB). Rule data from m264
// world/level/gamerules/GameRules.java (GR), GameRule.java (Rule), GameRuleCategory.java (GRC).
#include "Gui/MCGameRulesScreen.h"
#include "Gui/MCGuiDraw.h" // MCGui_Split = Font.split (MCGuiDraw.h:16)
#include "Gui/MCTooltip.h" // MCLang (MCTooltip.h:28)
#include "Gui/MCWidgets.h"

// Category ids in display order: GRC:12-18 registers player, mobs, spawning, drops, updates, chat, misc; the list
// sorts categories by getDescriptionId = "gamerule.category.<id>" (GRC:38-40, AGRS:312-314), i.e. by the id string.
const TCHAR* const GMCGameRuleCategoryIds[7] = {
    TEXT("chat"), TEXT("drops"), TEXT("misc"), TEXT("mobs"), TEXT("player"), TEXT("spawning"), TEXT("updates")
};

enum { GMCChat = 0, GMCDrops, GMCMisc, GMCMobs, GMCPlayer, GMCSpawning, GMCUpdates };

// YELLOW / GRAY (ChatFormatting.java:22-23, colours TextColor.java); -65536 red and -2039584 green are the
// edit-box text colours of AGRS:226,230.
static const int32 GMCYellow = 0xFFFF55, GMCGray = 0xAAAAAA;

// GR:26-90, GR:165-199
// Defaults: the third argument; advance_time/advance_weather use !SharedConstants.DEBUG_WORLD_RECREATE (GR:26-27),
// a debug flag defaulting to false (SharedConstants.java:112), so their default is true.
// Int bounds: atLeast(min) (GR:171-173) = no max; between(min,max) (GR:175-177).
static FMCGameRuleDef GMCBool(const TCHAR* Id, int32 Cat, bool Def)
{
    FMCGameRuleDef D; D.Id = Id; D.Category = Cat; D.bIsBool = true; D.bBoolDefault = Def; return D;
}
static FMCGameRuleDef GMCInt(const TCHAR* Id, int32 Cat, int32 Def, int32 Min, int32 Max = 0, bool bHasMax = false, bool bFeature = false)
{
    FMCGameRuleDef D; D.Id = Id; D.Category = Cat; D.bIsBool = false; D.IntDefault = Def; D.IntMin = Min; D.IntMax = Max; D.bHasMax = bHasMax; D.bNeedsMinecartImprovements = bFeature; return D;
}

static const FMCGameRuleDef GMCGameRuleTable[] = {
    GMCBool(TEXT("advance_time"), GMCUpdates, true),                            // GR:26
    GMCBool(TEXT("advance_weather"), GMCUpdates, true),                         // GR:27
    GMCBool(TEXT("allow_entering_nether_using_portals"), GMCMisc, true),        // GR:28
    GMCBool(TEXT("block_drops"), GMCDrops, true),                               // GR:29
    GMCBool(TEXT("block_explosion_drop_decay"), GMCDrops, true),                // GR:30
    GMCBool(TEXT("command_blocks_work"), GMCMisc, true),                        // GR:31
    GMCBool(TEXT("command_block_output"), GMCChat, true),                       // GR:32
    GMCBool(TEXT("drowning_damage"), GMCPlayer, true),                          // GR:33
    GMCBool(TEXT("elytra_movement_check"), GMCPlayer, true),                    // GR:34
    GMCBool(TEXT("ender_pearls_vanish_on_death"), GMCPlayer, true),             // GR:35
    GMCBool(TEXT("entity_drops"), GMCDrops, true),                              // GR:36
    GMCBool(TEXT("fall_damage"), GMCPlayer, true),                              // GR:37
    GMCBool(TEXT("fire_damage"), GMCPlayer, true),                              // GR:38
    GMCInt(TEXT("fire_spread_radius_around_player"), GMCUpdates, 128, -1),      // GR:39
    GMCBool(TEXT("forgive_dead_players"), GMCMobs, true),                       // GR:40
    GMCBool(TEXT("freeze_damage"), GMCPlayer, true),                            // GR:41
    GMCBool(TEXT("global_sound_events"), GMCMisc, true),                        // GR:42
    GMCBool(TEXT("immediate_respawn"), GMCPlayer, false),                       // GR:43
    GMCBool(TEXT("keep_inventory"), GMCPlayer, false),                          // GR:44
    GMCBool(TEXT("lava_source_conversion"), GMCUpdates, false),                 // GR:45
    GMCBool(TEXT("limited_crafting"), GMCPlayer, false),                        // GR:46
    GMCBool(TEXT("locator_bar"), GMCPlayer, true),                              // GR:47
    GMCBool(TEXT("log_admin_commands"), GMCChat, true),                         // GR:48
    GMCInt(TEXT("max_block_modifications"), GMCMisc, 32768, 1),                 // GR:49
    GMCInt(TEXT("max_command_forks"), GMCMisc, 65536, 0),                       // GR:50
    GMCInt(TEXT("max_command_sequence_length"), GMCMisc, 65536, 0),             // GR:51
    GMCInt(TEXT("max_entity_cramming"), GMCMobs, 24, 0),                        // GR:52
    GMCInt(TEXT("max_minecart_speed"), GMCMisc, 8, 1, 1000, true, true),        // GR:53-55, MINECART_IMPROVEMENTS
    GMCInt(TEXT("max_snow_accumulation_height"), GMCUpdates, 1, 0, 8, true),    // GR:56
    GMCBool(TEXT("mob_drops"), GMCDrops, true),                                 // GR:57
    GMCBool(TEXT("mob_explosion_drop_decay"), GMCDrops, true),                  // GR:58
    GMCBool(TEXT("mob_griefing"), GMCMobs, true),                               // GR:59
    GMCBool(TEXT("natural_health_regeneration"), GMCPlayer, true),              // GR:60
    GMCBool(TEXT("player_movement_check"), GMCPlayer, true),                    // GR:61
    GMCInt(TEXT("players_nether_portal_creative_delay"), GMCPlayer, 0, 0),      // GR:62-64
    GMCInt(TEXT("players_nether_portal_default_delay"), GMCPlayer, 80, 0),      // GR:65-67
    GMCInt(TEXT("players_sleeping_percentage"), GMCPlayer, 100, 0),             // GR:68
    GMCBool(TEXT("projectiles_can_break_blocks"), GMCDrops, true),              // GR:69
    GMCBool(TEXT("pvp"), GMCPlayer, true),                                      // GR:70
    GMCBool(TEXT("raids"), GMCMobs, true),                                      // GR:71
    GMCInt(TEXT("random_tick_speed"), GMCUpdates, 3, 0),                        // GR:72
    GMCBool(TEXT("reduced_debug_info"), GMCMisc, false),                        // GR:73
    GMCInt(TEXT("respawn_radius"), GMCPlayer, 10, 0),                           // GR:74
    GMCBool(TEXT("send_command_feedback"), GMCChat, true),                      // GR:75
    GMCBool(TEXT("show_advancement_messages"), GMCChat, true),                  // GR:76
    GMCBool(TEXT("show_death_messages"), GMCChat, true),                        // GR:77
    GMCBool(TEXT("spawner_blocks_work"), GMCMisc, true),                        // GR:78
    GMCBool(TEXT("spawn_mobs"), GMCSpawning, true),                             // GR:79
    GMCBool(TEXT("spawn_monsters"), GMCSpawning, true),                         // GR:80
    GMCBool(TEXT("spawn_patrols"), GMCSpawning, true),                          // GR:81
    GMCBool(TEXT("spawn_phantoms"), GMCSpawning, true),                         // GR:82
    GMCBool(TEXT("spawn_wandering_traders"), GMCSpawning, true),                // GR:83
    GMCBool(TEXT("spawn_wardens"), GMCSpawning, true),                          // GR:84
    GMCBool(TEXT("spectators_generate_chunks"), GMCPlayer, true),               // GR:85
    GMCBool(TEXT("spread_vines"), GMCUpdates, true),                            // GR:86
    GMCBool(TEXT("tnt_explodes"), GMCMisc, true),                               // GR:87
    GMCBool(TEXT("tnt_explosion_drop_decay"), GMCDrops, false),                 // GR:88
    GMCBool(TEXT("universal_anger"), GMCMobs, false),                           // GR:89
    GMCBool(TEXT("water_source_conversion"), GMCUpdates, true),                 // GR:90
};

// GameRule.serialize (Rule.java:68-70) via the registered commandResultFunction: int -> i (GR:197);
// bools serialize as "true"/"false" (value.toString()).
static FString GMCSerializeInt(int32 V) { return FString::FromInt(V); }

// GameRule.deserialize (Rule.java:72-80): the argument parses the whole string, trailing characters fail.
// Bool: BooleanArgument wraps brigadier BoolArgumentType.bool() (BooleanArgument.java:12).
static bool GMCParseBool(const FString& S, bool& Out)
{
    if (S.Equals(TEXT("true"), ESearchCase::CaseSensitive)) { Out = true; return true; }
    if (S.Equals(TEXT("false"), ESearchCase::CaseSensitive)) { Out = false; return true; }
    return false;
}

// Int: IntegerArgumentType.integer(min, max) (IntegerArgument.java:23), bounds inclusive; StringReader.readInt
// takes an optional '-' then digits, and GameRule.java:76 rejects trailing characters.
static bool GMCParseInt(const FMCGameRuleDef& D, const FString& S, int32& Out)
{
    FString T = S;
    int32 Pos = 0;
    if (T.StartsWith(TEXT("-"))) Pos = 1;
    if (Pos >= T.Len()) return false;
    const bool bNeg = Pos == 1;
    int64 V = 0;
    for (; Pos < T.Len(); ++Pos)
    {
        const TCHAR C = T[Pos];
        if (C < TEXT('0') || C > TEXT('9')) return false; // readInt stops at the first non-digit; the rest must be empty (Rule.java:76)
        V = V * 10 + (C - TEXT('0'));
        if (V > 2147483648LL) return false; // Integer.parseInt fails
    }
    if (bNeg) V = -V;
    if (V > (int64)MAX_int32) return false;
    const int32 IV = (int32)V;
    if (IV < D.IntMin) return false;
    if (D.bHasMax && IV > D.IntMax) return false;
    Out = IV;
    return true;
}

// repositionEntries (ASL:139-148): y = getFirstEntryY() - (int)scrollAmount, each entry adds its height;
// getFirstEntryY = getY() + 2 (ASL:100-102 pattern as MCKeyBindsScreen.cpp:125-130), ITEM_HEIGHT 24 (AGRS:255,264).
int32 FMCGameRulesScreen::RowTop(int32 Index) const
{
    int32 Y = ListY() + 2 - (int32)ScrollAmount;
    for (int32 I = 0; I < Index && I < Rows.Num(); ++I) Y += 24;
    return Y;
}

// scrollerHeight, resizingScrollbar true (ASA:99-103,149): clamp((int)((float)(height * height) / contentHeight), 32, max(height - 8, 32)).
int32 FMCGameRulesScreen::ScrollerHeight() const
{
    return FMath::Clamp((int32)((float)(ListH(GuiH) * ListH(GuiH)) / (float)FMath::Max(1, ContentHeight())), 32, FMath::Max(ListH(GuiH) - 8, 32));
}

// scrollBarY (ASA:109-113): getY() when not scrollable, else max(getY(), (int)(scrollAmount * (height - scrollerHeight) / maxScrollAmount) + getY()).
int32 FMCGameRulesScreen::ScrollBarY() const
{
    if (MaxScroll() == 0) return ListY();
    return FMath::Max(ListY(), (int32)(ScrollAmount * (double)(ListH(GuiH) - ScrollerHeight()) / (double)MaxScroll()) + ListY());
}

void FMCGameRulesScreen::SetScrollAmount(double NewAmount) { ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)MaxScroll()); } // ASA:66-68

// init (AGRS:68-80) + setInitialFocus (AGRS:94-99). Does not touch OnDone/OnCancel (the card).
void FMCGameRulesScreen::Open(bool bInWorldArg)
{
    this->bInWorld = bInWorldArg;
    this->bWaitingServer = bInWorldArg; // IWGS:40-45: loading dots until the server values arrive; WCS:12-15 lists at once
    Table.Reset();
    Current.Reset();
    Initial.Reset();
    States.Reset();
    ServerIds.Reset();
    for (const FMCGameRuleDef& D : GMCGameRuleTable)
    {
        Table.Add(D);
        const FString S = D.bIsBool ? FString(D.bBoolDefault ? TEXT("true") : TEXT("false")) : FString::FromInt(D.IntDefault); // Rule.java:68-70 value.toString()
        Current.Add(S);
        Initial.Add(S); // initialValues: the defaults here, the server values in Values() (IWGS:27,109-114)
        FMCRowState ST;
        ST.Input.Value = S; // input.setValue(getAsString) (AGRS:222)
        States.Add(ST);
    }
    Search = FMCEditBox();
    Search.W = 200; // AGRS:63:
    Search.H = 15;
    Search.Hint = MCLang(TEXT("gui.game_rule.search")); // setHint (AGRS:64; MCLang.generated.h:4440)
    LastSearch.Empty();
    Focus = 0; // setInitialFocus -> searchBox (AGRS:94-99)
    ScrollAmount = 0.0;
    bScrolling = false;
    bLostInvalid = false;
    Populate();
}

// onGameRuleValuesUpdated (IWGS:88-107): first call only; the rules present in the server map become the list
// (serverProvidedRules, IWGS:91-97, GameRules(serverProvidedRules) IWGS:102-103); a value that fails to deserialize
// keeps the rule default (IWGS:109-114).
void FMCGameRulesScreen::Values(const TMap<FString,FString>& FromServer)
{
    if (!bWaitingServer) return; // receivedServerValues guard (IWGS:89)
    bWaitingServer = false;      // the loading dots are removed (IWGS:98-100)
    ServerIds.Reset();
    for (const TPair<FString,FString>& P : FromServer)
    {
        int32 Idx = INDEX_NONE;
        for (int32 I = 0; I < Table.Num(); ++I) if (P.Key == Table[I].Id || P.Key == FString(TEXT("minecraft:")) + Table[I].Id) { Idx = I; break; }
        if (Idx == INDEX_NONE) continue; // BuiltInRegistries.GAME_RULE.getValue(key) != null (IWGS:92-93)
        ServerIds.Add(Table[Idx].Id);            // serverProvidedRules.add(rule) (IWGS:94)
        const FMCGameRuleDef& D = Table[Idx];
        if (D.bIsBool)
        {
            bool bV = false;
            if (GMCParseBool(P.Value, bV)) { Current[Idx] = bV ? TEXT("true") : TEXT("false"); Initial[Idx] = Current[Idx]; } // initializeGameRuleValue (IWGS:109-114)
        }
        else
        {
            int32 V = 0;
            if (GMCParseInt(D, P.Value, V)) { Current[Idx] = GMCSerializeInt(V); Initial[Idx] = Current[Idx]; }
        }
    }
    Populate(); // the rule list is built from the server-provided rules (IWGS:102-105)
}

// populateChildren (AGRS:270-329): filter on id / readable name / category label / description (AGRS:289-291,331-346,
// toLowerCase(ROOT).contains), group by category sorted by category descriptionId (AGRS:312-314), rules within a
// category sorted by GameRule::getDescriptionId (AGRS:325; the "gamerule." prefix is common, so by id).
void FMCGameRulesScreen::Populate()
{
    Rows.Reset();
    for (int32 I = 0; I < States.Num(); ++I) // clearEntries: new entries show gameRules.getAsString (AGRS:222); an entry that was invalid stays in invalidEntries for good (AGRS:47)
    {
        bLostInvalid |= States[I].bInvalid;
        States[I] = FMCRowState();
        States[I].Input.Value = Current[I]; States[I].Input.Cursor = States[I].Input.Highlight = Current[I].Len(); // setValue moves the cursor to the end
    }
    const FString Filter = Search.Value.ToLower(); // AGRS:273
    TArray<TArray<int32>> Buckets;
    Buckets.SetNum(7);
    for (int32 I = 0; I < Table.Num(); ++I)
    {
        const FMCGameRuleDef& D = Table[I];
        if (!bInWorld && D.bNeedsMinecartImprovements && !bMinecartImprovements) continue;
        if (bInWorld && !ServerIds.Contains(D.Id)) continue; // IWGS:91-97: only the rules the server sent
        const FString Name = MCLang(*FString::Printf(TEXT("gamerule.minecraft.%s"), D.Id)); // readableName = translatable(getDescriptionId()) (AGRS:286, Rule.java:64-66)
        const FString CatLabel = MCLang(*FString::Printf(TEXT("gamerule.category.minecraft.%s"), GMCGameRuleCategoryIds[D.Category])); // GRC:38-40
        const FString DescKey = FString::Printf(TEXT("gamerule.minecraft.%s.description"), D.Id); // AGRS:287
        const FString Desc = MCLang(*DescKey);
        const bool bHasDesc = Desc != DescKey; // isTranslationResolvable (AGRS:288; Language.java:96-97: missing key -> the key itself)
        const bool bMatch = FString(D.Id).ToLower().Contains(Filter)
            || Name.ToLower().Contains(Filter)
            || CatLabel.ToLower().Contains(Filter)
            || (bHasDesc && Desc.ToLower().Contains(Filter)); // matchesFilter (AGRS:331-346)
        if (bMatch) Buckets[D.Category].Add(I);
    }
    for (int32 C = 0; C < 7; ++C)
    {
        if (Buckets[C].IsEmpty()) continue; // a category with no matching rule gets no header (HashMap only holds populated categories, AGRS:272,307)
        FMCRuleRow H;
        H.bIsCategory = true;
        H.Category = C;
        Rows.Add(H); // CategoryRuleEntry (AGRS:317-321)
        TArray<int32>& Ids = Buckets[C];
        Ids.Sort([](int32 A, int32 B) { return FCString::Strcmp(GMCGameRuleTable[A].Id, GMCGameRuleTable[B].Id) < 0; }); // sorted by getDescriptionId (AGRS:325)
        for (int32 R : Ids)
        {
            FMCRuleRow Row;
            Row.RuleIndex = R;
            Rows.Add(Row);
        }
    }
    LastSearch = Search.Value;
    SetScrollAmount(ScrollAmount); // refreshScrollAmount after the rebuild (ASL:190 pattern, MCKeyBindsScreen.cpp:156)
}

// The search box responder (AGRS:65): filterGameRules repopulates and resets the scroll (AGRS:125-131).
void FMCGameRulesScreen::ResponderSearch()
{
    if (Search.Value == LastSearch) return;
    Populate();          // populateChildren(filter) (AGRS:127)
    SetScrollAmount(0.0); // setScrollAmount(0.0) (AGRS:128)
    LastSearch = Search.Value;
}

// setFocused handoff (EditBox.java:558-569): the focused widget's bFocused follows Focus; input events arrive
// between frames, so Key/Char/Click sync the flags instead of waiting for Draw (MCCommandBlockScreen.cpp:280-288 precedent).
void FMCGameRulesScreen::SyncFocus()
{
    Search.bFocused = Focus == 0;
    for (int32 I = 0; I < Rows.Num(); ++I)
    {
        const FMCRuleRow& Row = Rows[I];
        if (!Row.bIsCategory && !Table[Row.RuleIndex].bIsBool) States[Row.RuleIndex].Input.bFocused = Focus == I + 1;
    }
}

// The integer input responder (AGRS:223-233): deserialize success -> text colour -2039584 (the EditBox default),
// clearInvalid, gameRules.set; failure -> text colour -65536 (drawn as an overlay, MCEditBox has no colour field), markInvalid.
void FMCGameRulesScreen::ResponderInt(int32 RuleIndex)
{
    const FMCGameRuleDef& D = Table[RuleIndex];
    int32 V = 0;
    if (GMCParseInt(D, States[RuleIndex].Input.Value, V))
    {
        States[RuleIndex].bInvalid = false;                 // clearInvalid (AGRS:106-109,227)
        Current[RuleIndex] = GMCSerializeInt(V);             // gameRules.set; serialize i -> i (GR:197)
    }
    else States[RuleIndex].bInvalid = true;                 // markInvalid (AGRS:101-104,231)
}

// onPress -> cycleValue(1) over BOOLEAN_OPTIONS [TRUE, FALSE] (ACB:60-74, CB:17): a two-value cycle is a toggle.
// The new value goes to gameRules.set (AGRS:141).
void FMCGameRulesScreen::ToggleBool(int32 RuleIndex)
{
    Current[RuleIndex] = Current[RuleIndex] == TEXT("true") ? TEXT("false") : TEXT("true");
}

// onDone (IWGS:48-56): only the changed rules — current != initial (IWGS:84-86) — id -> serialized value.
void FMCGameRulesScreen::DonePressed()
{
    TMap<FString,FString> Changed;
    for (int32 I = 0; I < Table.Num(); ++I)
        if (Current[I] != Initial[I]) Changed.Add(Table[I].Id, Current[I]);
    if (OnDone) OnDone(Changed); // closeAndApplyChanges (WCS:18-20, IWGS:55) is the caller's job
}

// The rule list: background, scissor, rows, separators, scrollbar (ASL:216-223 order), then the hovered row tooltip.
void FMCGameRulesScreen::DrawList(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
    const int32 ListBottom = ListY() + ListH(GuiH);
    const int32 RowL = RowLeft(GuiW);
    // extractListBackground (ASL:229-243): blit(x = getX() = 0, y = getY(), u = getRight(), v = getBottom() + scrollAmount,
    // w = getWidth(), h = getHeight(), 32, 32); the list spans the screen width (ASL:174-176, AGRS:90).
    L.Texture(TEXT("textures/gui/menu_list_background.png"), 0, ListY(), GuiW, ListBottom + ScrollAmount, GuiW, ListH(GuiH), 32, 32);
    // enableScissor (ASL:245-252): Math.clamp each corner to the screen.
    L.Clip(0.0, FMath::Clamp((double)ListY(), 0.0, (double)GuiH), (double)GuiW, FMath::Clamp((double)ListBottom, 0.0, (double)GuiH));
    int32 HoverRow = INDEX_NONE;
    const bool bOver = My >= ListY() && My < ListBottom; // hovered needs the list and its scissor
    for (int32 I = 0; I < Rows.Num(); ++I)
    {
        const int32 Top = RowTop(I);
        if (Top + 24 < ListY() || Top > ListBottom) continue; // child.getY() + getHeight() >= getY() && getY() <= getBottom (ASL:351)
        const FMCRuleRow& Row = Rows[I];
        const int32 ContentY = Top + 2; // getContentY (ASL Entry:474-476)
        if (Row.bIsCategory)
        {
            // CategoryRuleEntry (AGRS:154-169): FocusableTextWidget centred at (getContentXMiddle - w/2, getContentYMiddle - h/2);
            // width = font.width(label) + 8, height = 9 + 8 (FocusableTextWidget.java:122,128); text at widget + padding 4 (:89-96).
            // Label = translatable("gamerule.category.<id>") BOLD YELLOW UNDERLINE (AGRS:319, GRC:38-40).
            FMCRichText T = MCPlainText(MCLang(*FString::Printf(TEXT("gamerule.category.minecraft.%s"), GMCGameRuleCategoryIds[Row.Category])));
            for (FMCTextRun& Run : T) { Run.bHasColor = true; Run.Color = GMCYellow; Run.bBold = true; Run.bUnderlined = true; }
            const int32 TW = L.WidthOf(T) + 8;
            const int32 WX = RowL + 2 + 216 / 2 - TW / 2;  // getContentXMiddle - getWidth() / 2 (ASL Entry:490-496; content width 220 - 4)
            const int32 WY = ContentY + 20 / 2 - 17 / 2;   // getContentYMiddle - getHeight() / 2 (ASL Entry:478-484; content height 24 - 4)
            L.String(T, WX + 4, WY + 4, -1);
        }
        else
        {
            const FMCGameRuleDef& D = Table[Row.RuleIndex];
            // GameRuleEntry (AGRS:187-214): label = font.split(readableName, 170) (:193); extractLabel draws one line at
            // (rowLeft, rowTop + 5) or two at rowTop and rowTop + 10 (:206-213), rowTop = getContentY, rowLeft = getContentX.
            TArray<FMCRichText> Lines;
            MCGui_Split(MCPlainText(MCLang(*FString::Printf(TEXT("gamerule.minecraft.%s"), D.Id))), 170, Lines);
            const int32 LX = RowL + 2; // getContentX (ASL Entry:470-472)
            if (Lines.Num() == 1) L.String(Lines[0], LX, ContentY + 5, -1);
            else if (Lines.Num() >= 2)
            {
                L.String(Lines[0], LX, ContentY, -1);
                L.String(Lines[1], LX, ContentY + 10, -1);
            }
            const int32 WX = RowL + 218 - 45; // getContentRight() - 45 (AGRS:148,240; ASL Entry:498-500: content right = rowLeft + 2 + 216)
            if (D.bIsBool)
            {
                // BooleanRuleEntry (AGRS:133-152): CycleButton.onOffBuilder(...).displayOnlyValue().create(10, 5, 44, 20, ...),
                // repositioned to (getContentRight - 45, getContentY); VALUE state -> the label is only options.on/off (CB:88-91,117-119),
                // default sprite (CB:47-53).
                FMCButton B;
                B.X = WX;
                B.Y = ContentY;
                B.W = 44;
                B.H = 20;
                B.Text = MCPlainText(MCLang(Current[Row.RuleIndex] == TEXT("true") ? TEXT("options.on") : TEXT("options.off"))); // MCLang.generated.h:6821,6823
                B.bFocused = Focus == I + 1;
                B.bKeyboard = B.bFocused; // keyboard focus highlights the sprite (AW:223-230 via FMCButton::Draw)
                B.Draw(L, bOver ? Mx : -1, bOver ? My : -1, NowMs);
            }
            else
            {
                // IntegerRuleEntry (AGRS:216-244): EditBox 44x20 at (getContentRight - 45, getContentY), value = getAsString.
                FMCEditBox& In = States[Row.RuleIndex].Input;
                In.X = WX;
                In.Y = ContentY;
                In.W = 44;
                In.H = 20;
                In.bFocused = Focus == I + 1;
                In.Draw(L, NowMs);
                if (States[Row.RuleIndex].bInvalid) // setTextColor(-65536) (AGRS:230); the text sits at (x + 4, y + (20 - 8) / 2) bordered (MCEditBox.cpp:17-18)
                    L.String(MCPlainText(In.Value), WX + 4, ContentY + (20 - 8) / 2, -65536, true);
            }
            if (bOver && Mx >= RowL && My >= Top && Mx < RowL + 220 && My < Top + 24) HoverRow = I; // the entry rectangle (ASL:164-172)
        }
    }
    L.Unclip(); // disableScissor (ASL:220)
    // extractListSeparators (ASL:225-227 -> Screen.java:512-519): header at top - 2, footer at bottom, height 2, texture 32x2.
    L.Texture(TEXT("textures/gui/header_separator.png"), 0, ListY() - 2, 0, 0, GuiW, 2, 32, 2);
    L.Texture(TEXT("textures/gui/footer_separator.png"), 0, ListBottom, 0, 0, GuiW, 2, 32, 2);
    // extractScrollbar (ASA:115-140): scrollable -> background then scroller.
    if (MaxScroll() > 0)
    {
        L.Sprite(TEXT("widget/scroller_background"), ScrollBarX(GuiW), ListY(), 6, ListH(GuiH));
        L.Sprite(TEXT("widget/scroller"), ScrollBarX(GuiW), ScrollBarY(), 6, ScrollerHeight());
    }
    // The hovered rule entry sets its tooltip for the next frame at the mouse position (AGRS:348-355); category
    // entries have no tooltip (AGRS:155). Lines (AGRS:292-305): literal id YELLOW, the description split at 150 when
    // resolvable, then translatable("editGamerule.default", serialize(default)) GRAY.
    if (HoverRow != INDEX_NONE)
    {
        const FMCGameRuleDef& D = Table[Rows[HoverRow].RuleIndex];
        TArray<FMCRichText> Lines;
        FMCRichText IdLine;
        FMCTextRun IdRun;
        IdRun.Text = D.Id; // Component.literal(gameRule.id()).withStyle(YELLOW) (AGRS:292)
        IdRun.bHasColor = true;
        IdRun.Color = GMCYellow;
        IdLine.Add(IdRun);
        Lines.Add(IdLine);
        const FString DescKey = FString::Printf(TEXT("gamerule.minecraft.%s.description"), D.Id);
        const FString Desc = MCLang(*DescKey);
        if (Desc != DescKey) MCGui_Split(MCPlainText(Desc), 150, Lines); // font.split(description, 150) (AGRS:288,297-300)
        FMCRichText DefLine;
        FMCTextRun DefRun;
        FString DefText = MCLang(TEXT("editGamerule.default")); // "Default: %s" (MCLang.generated.h:3701)
        const FString DefValue = D.bIsBool ? FString(D.bBoolDefault ? TEXT("true") : TEXT("false")) : FString::FromInt(D.IntDefault); // serialize(defaultValue()) (AGRS:293, Rule.java:68-70)
        const int32 Ph = DefText.Find(TEXT("%s"), ESearchCase::CaseSensitive);
        if (Ph != INDEX_NONE) DefText = DefText.Left(Ph) + DefValue + DefText.Mid(Ph + 2);
        DefRun.Text = DefText;
        DefRun.bHasColor = true;
        DefRun.Color = GMCGray; // ChatFormatting.GRAY (AGRS:294)
        DefLine.Add(DefRun);
        Lines.Add(DefLine);
        MCTooltip_Draw(L, GuiW, GuiH, Mx, My, Lines); // setTooltipForNextFrame + the deferred tooltip pass (AGRS:353, Screen.java:118-124)
    }
}

void FMCGameRulesScreen::Draw(FMCGuiList& L, int32 NewGuiW, int32 NewGuiH, int32 Mx, int32 My, double NowMs)
{
    GuiW = NewGuiW;
    GuiH = NewGuiH; SetScrollAmount(ScrollAmount); // refreshScrollAmount
    L.MenuBackground(GuiW, GuiH, bInWorld); // the card: true in a world, false without one
    // Title (AGRS:44,70-72): the header is a vertical LinearLayout spacing 4 holding StringWidget(TITLE) + search box;
    // content height 9 + 4 + 15 = 28 centred in the 36px header (AGRS:59, HFL:107-110) -> title y = (36 - 28) / 2 = 4.
    const FMCRichText Title = MCPlainText(MCLang(TEXT("editGamerule.title"))); // MCLang.generated.h:3708
    L.Centered(Title, GuiW / 2, 4, -1);
    // Search box (AGRS:62-66): 200x15 centred, y = 4 + 9 + 4 = 17.
    Search.X = (GuiW - 200) / 2;
    Search.Y = 4 + 9 + 4;
    Search.W = 200;
    Search.H = 15;
    Search.bFocused = Focus == 0; // setInitialFocus (AGRS:94-99)
    Search.Draw(L, NowMs);
    if (bWaitingServer)
    {
        // LoadingDotsWidget (LDW:18-29): bounds (0, 0, font.width(message), 2 + 9 + 6 + 9 + 2 = 28), message at
        // (centerX - w/2, y + 2, -1), dots at (centerX - dotsW/2, bottom - 11, -8355712). The contents frame sits at
        // min(headerHeight + 30, screenH - footerHeight - contentsH) = min(66, GuiH - 61) (HFL:117-119), child centred.
        const FMCRichText Msg = MCPlainText(MCLang(TEXT("editGamerule.inGame.downloadingGamerules"))); // IWGS:26; MCLang.generated.h:3707
        const int32 MW = L.WidthOf(Msg);
        const int32 WX = GuiW / 2 - MW / 2;
        const int32 WY = FMath::Min(66, GuiH - 33 - 28);
        L.String(Msg, WX, WY + 2, -1);
        static const TCHAR* Frames[] = { TEXT("O o o"), TEXT("o O o"), TEXT("o o O"), TEXT("o O o") }; // LDT:4
        const int32 Frame = (int32)(NowMs / 300.0) % 4; // (int)(timeMs / 300L % FRAMES.length) (LDT:7-9)
        const FMCRichText Dots = MCPlainText(Frames[Frame]);
        L.String(Dots, WX + MW / 2 - L.WidthOf(Dots) / 2, WY + 28 - 11, -8355712); // centerX - dotsW/2, bottom - 9 - 2 (LDW:25,29)
    }
    else DrawList(L, Mx, My, NowMs);
    // Footer (AGRS:75-77): horizontal LinearLayout spacing 8, Done (GUI_DONE -> onDone) then Cancel (GUI_CANCEL ->
    // onClose), default width 150 height 20 (Button.java:12-15), centred in the 33px footer (HFL:111-114).
    const int32 FooterY = GuiH - 33 + (33 - 20) / 2;
    const int32 RowX = GuiW / 2 - (150 + 8 + 150) / 2;
    bool bAnyInvalid = bLostInvalid; // updateDoneButton (AGRS:111-115): Done active only when invalidEntries is empty
    for (const FMCRowState& ST : States) if (ST.bInvalid) { bAnyInvalid = true; break; }
    FMCButton Done;
    Done.X = RowX;
    Done.Y = FooterY;
    Done.W = 150;
    Done.H = 20;
    Done.Text = MCPlainText(MCLang(TEXT("gui.done"))); // CommonComponents.GUI_DONE (AGRS:76; MCLang.generated.h:4345)
    Done.bActive = !bAnyInvalid;
    Done.bFocused = Focus == Rows.Num() + 1;
    Done.bKeyboard = Done.bFocused;
    Done.Draw(L, Mx, My, NowMs);
    FMCButton Cancel;
    Cancel.X = RowX + 158; // 150 + spacing 8 (AGRS:75)
    Cancel.Y = FooterY;
    Cancel.W = 150;
    Cancel.H = 20;
    Cancel.Text = MCPlainText(MCLang(TEXT("gui.cancel"))); // CommonComponents.GUI_CANCEL (AGRS:77; MCLang.generated.h:4308)
    Cancel.bFocused = Focus == Rows.Num() + 2;
    Cancel.bKeyboard = Cancel.bFocused;
    Cancel.Draw(L, Mx, My, NowMs);
}

bool FMCGameRulesScreen::Click(double Mx, double My)
{
    // The search box (AGRS:63): EditBox.onClick needs bFocused first (MCCreateWorldScreen.cpp:501-508 precedent, EB:406-413).
    if (Mx >= Search.X && My >= Search.Y && Mx < Search.X + Search.W && My < Search.Y + Search.H)
    {
        Focus = 0;
        SyncFocus();
        Search.Click(Mx, false);
        return true;
    }
    if (!bWaitingServer && My >= ListY() && My < ListY() + ListH(GuiH)) // rows scrolled under the header or footer take no clicks
    {
        const int32 RowL = RowLeft(GuiW);
        for (int32 I = 0; I < Rows.Num(); ++I)
        {
            const int32 Top = RowTop(I);
            if (Mx < RowL || My < Top || Mx >= RowL + 220 || My >= Top + 24) continue; // the entry rectangle (ASL:164-172)
            if (Rows[I].bIsCategory) return true; // the FocusableTextWidget has no click action (AGRS:154-169)
            if (Mx < RowL + 173 || Mx >= RowL + 217 || My < Top + 2 || My >= Top + 22) return true; // only the row's own widget takes the focus
            Focus = I + 1;
            SyncFocus();
            const int32 Idx = Rows[I].RuleIndex;
            const int32 WX = RowL + 173; // getContentRight() - 45 (AGRS:148,240)
            if (Table[Idx].bIsBool)
            {
                if (Mx >= WX && My >= Top + 2 && Mx < WX + 44 && My < Top + 22) { MCUi_Mark(); ToggleBool(Idx); } // onPress -> cycleValue (ACB:60-74)
            }
            else States[Idx].Input.Click(Mx, false); // EB:406-413, bFocused set by SyncFocus
            return true;
        }
    }
    // Footer (AGRS:75-77): Done fires onDone only while active — an inactive widget does not consume the click
    // (AW:122-125 isActive, MCKeyBindsScreen.cpp:390 precedent); Cancel fires onClose (AGRS:77).
    const int32 FooterY = GuiH - 33 + (33 - 20) / 2;
    const int32 RowX = GuiW / 2 - (150 + 8 + 150) / 2;
    bool bAnyInvalid = bLostInvalid; // updateDoneButton (AGRS:111-115)
    for (const FMCRowState& ST : States) if (ST.bInvalid) { bAnyInvalid = true; break; }
    if (!bAnyInvalid && Mx >= RowX && My >= FooterY && Mx < RowX + 150 && My < FooterY + 20)
    {
        MCUi_Mark(); DonePressed();
        return true;
    }
    if (Mx >= RowX + 158 && My >= FooterY && Mx < RowX + 308 && My < FooterY + 20)
    {
        MCUi_Mark(); if (OnCancel) OnCancel();
        return true;
    }
    // isOverScrollbar (ASA:75-77): x in [scrollBarX, scrollBarX + 6], y in [getY, getBottom).
    bScrolling = MaxScroll() > 0 && Mx >= ScrollBarX(GuiW) && Mx <= ScrollBarX(GuiW) + 6 && My >= ListY() && My < ListY() + ListH(GuiH);
    return bScrolling;
}

// keyPressed: Escape closes (AGRS:77 onClose); Tab cycles the focus (setInitialFocus starts at the search box, AGRS:94-99);
// Enter (40) / Space (44) / keypad Enter (88) press the focused button only (the card); every other key goes to the
// focused edit box (the search box responder repopulates on change, AGRS:65,125-131; the integer responder is AGRS:223-233).
bool FMCGameRulesScreen::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip)
{
    if (Vk == 41) // Escape
    {
        if (OnCancel) OnCancel();
        return true;
    }
    const int32 Count = Rows.Num() + 3; // search + one focus stop per row + Done + Cancel
    if (Vk == 9 || Vk == 43) // Tab
    {
        Focus = (Focus + (bShift ? Count - 1 : 1)) % Count;
        SyncFocus();
        if (Focus >= 1 && Focus <= Rows.Num()) // setFocused -> scrollToEntry (ASL)
        {
            const int32 Top = RowTop(Focus - 1), Up = Top - ListY() - 2, Down = ListY() + ListH(GuiH) - Top - 24 - 24;
            if (Up < 0) SetScrollAmount(ScrollAmount + Up);
            if (Down < 0) SetScrollAmount(ScrollAmount - Down);
        }
        return true;
    }
    SyncFocus(); // the focused edit box needs its bFocused flag before Key routes to it (EditBox.java:286-288)
    const bool bPress = Vk == 40 || Vk == 44 || Vk == 88;
    if (bPress)
    {
        if (Focus == 0) { Search.Key(Vk, bShift, bCtrl, Clip); ResponderSearch(); return true; }
        if (Focus >= 1 && Focus <= Rows.Num())
        {
            const FMCRuleRow& Row = Rows[Focus - 1];
            if (Row.bIsCategory) return true; // the FocusableTextWidget has no press action
            const int32 Idx = Row.RuleIndex;
            if (Table[Idx].bIsBool) ToggleBool(Idx); // the CycleButton press (ACB:60-66)
            else { States[Idx].Input.Key(Vk, bShift, bCtrl, Clip); ResponderInt(Idx); }
            return true;
        }
        if (Focus == Rows.Num() + 1)
        {
            bool bAnyInvalid = bLostInvalid; // the Done button is inactive while an entry is invalid (AGRS:111-115)
            for (const FMCRowState& ST : States) if (ST.bInvalid) { bAnyInvalid = true; break; }
            if (!bAnyInvalid) DonePressed();
            return true;
        }
        if (Focus == Rows.Num() + 2)
        {
            if (OnCancel) OnCancel();
            return true;
        }
    }
    if (Focus == 0) { Search.Key(Vk, bShift, bCtrl, Clip); ResponderSearch(); return true; }
    if (Focus >= 1 && Focus <= Rows.Num())
    {
        const FMCRuleRow& Row = Rows[Focus - 1];
        if (!Row.bIsCategory && !Table[Row.RuleIndex].bIsBool)
        {
            States[Row.RuleIndex].Input.Key(Vk, bShift, bCtrl, Clip);
            ResponderInt(Row.RuleIndex);
        }
    }
    return true;
}

void FMCGameRulesScreen::Char(TCHAR C)
{
    SyncFocus(); // charTyped needs the focused box's bFocused flag (EditBox.java:370)
    if (Focus == 0) { Search.Char(C); ResponderSearch(); return; } // EB:369-383 + the responder (AGRS:65)
    if (Focus >= 1 && Focus <= Rows.Num())
    {
        const FMCRuleRow& Row = Rows[Focus - 1];
        if (!Row.bIsCategory && !Table[Row.RuleIndex].bIsBool)
        {
            States[Row.RuleIndex].Input.Char(C);
            ResponderInt(Row.RuleIndex);
        }
    }
}

// mouseScrolled on the list (ASA:28-35): scrollAmount - scrollY * scrollRate; scrollRate = defaultEntryHeight / 2
// = 24 / 2 = 12 int division (ASL:40, AGRS:264).
void FMCGameRulesScreen::Wheel(double ScrollY)
{
    if (!MCGui_MouseIn(0, ListY(), GuiW, ListY() + ListH(GuiH))) return; // the wheel turns the list only while the mouse is over it (ContainerEventHandler.java:79-81)
    if (MaxScroll() > 0) SetScrollAmount(ScrollAmount - ScrollY * 12.0);
}
// mouseDragged (ASA:38-55): the scroll bar drag while grabbed.
void FMCGameRulesScreen::Drag(double My, double DY)
{
    if (!bScrolling) return;
    if (My < ListY()) { SetScrollAmount(0.0); return; }
    if (My > ListY() + ListH(GuiH)) { SetScrollAmount(MaxScroll()); return; }
    const double Max = FMath::Max(1, MaxScroll());
    SetScrollAmount(ScrollAmount + DY * Max / (double)FMath::Max(1, ListH(GuiH) - ScrollerHeight()));
}

// The rules a player changed on the create world screen before (AbstractGameRulesScreen gets a copy of them).
void FMCGameRulesScreen::Preset(const TMap<FString,FString>& Changed)
{
    for (int32 I = 0; I < Table.Num(); ++I) if (const FString* V = Changed.Find(Table[I].Id)) Current[I] = *V;
    Populate();
}

bool FMCGameRulesScreen::HasPendingChanges() const // IWGS:80-86
{
    for (int32 I = 0; I < Table.Num(); ++I) if (Current[I] != Initial[I]) return true;
    return false;
}
