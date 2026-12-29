#include "Gui/MCBeaconScreen.h"
#include "Gui/MCEffectIcons.h"
#include "Gui/MCScreen.h" // GMCScr.LastGuiW/H: gui size of the last paint, used by the tooltip positioner's screen-edge clamps (MCScreen.h:126).

// BEACON_EFFECTS tier lists (BeaconBlockEntity.java:54-59) as MobEffect registry ids (MobEffectIds.java:8-18
// registration order: SPEED=0, HASTE=2, RESISTANCE=10, JUMP_BOOST=7, STRENGTH=4, REGENERATION=9).
// Button order below = addRenderableWidget order (BeaconScreen.java:66-102).
static const int32 MCBeaconBtnX[6] = { 53, 77, 53, 77, 65, 144 }; // tiers 0-2: Left + 76 + c*24 - totalWidth/2 with totalWidth = count*22 + (count-1)*2 (BeaconScreen.java:70,75);
                                                                   // tier 3 effect: Left + 167 + 0*24 - 46/2 (BeaconScreen.java:83-84,89).
static const int32 MCBeaconBtnY[6] = { 22, 22, 47, 47, 72, 47 };  // tiers 0-2: Top + 22 + tier*25 (BeaconScreen.java:75); tier 3: Top + 47 (:89).
static const int32 MCBeaconBtnEff[6] = { 0, 2, 10, 7, 4, 9 };     // tier0 SPEED,HASTE; tier1 RESISTANCE,JUMP_BOOST; tier2 STRENGTH; tier3 REGENERATION (BeaconBlockEntity.java:54-59).

// Tier of a BEACON_EFFECTS entry (BeaconBlockEntity.java:54-59); -1 when the effect is not a beacon effect.
static int32 MCBeaconEffectTier(int32 EffectId)
{
	switch (EffectId)
	{
	case 0: case 2: return 0;  // SPEED, HASTE.
	case 10: case 7: return 1; // RESISTANCE, JUMP_BOOST.
	case 4: return 2;          // STRENGTH.
	case 9: return 3;          // REGENERATION.
	default: return -1;
	}
}

// extractContents sprite choice (BeaconScreen.java:242-256): disabled wins, then selected, then highlighted (isHighlighted = isHovered for mouse input,
// AbstractWidget.java:223-226; isHovered = plain rect under the mouse, :61-63,321-323).
static const TCHAR* MCBeaconButtonSprite(bool bActive, bool bSelected, bool bHover)
{
	if (!bActive) { return TEXT("container/beacon/button_disabled"); }  // :33,244-245.
	if (bSelected) { return TEXT("container/beacon/button_selected"); } // :34,246-247.
	if (bHover) { return TEXT("container/beacon/button_highlighted"); } // :35,248-249.
	return TEXT("container/beacon/button");                             // :36,250-251.
}

// Mob effect icon sprite: Hud.getMobEffectSprite = "mob_effect/<name>" (Hud.java:525-527), names from the MCEffectIcons table.
static void MCBeaconEffectIcon(FMCGuiList& L, int32 EffectId, int32 X, int32 Y)
{
	const FMCEffectInfo* Info = MCEffect_Info(EffectId);
	if (Info) { L.Sprite(FString::Printf(TEXT("mob_effect/%s"), Info->Name), X + 2, Y + 2, 18, 18); } // extractIcon at (x+2, y+2) 18x18 (BeaconScreen.java:213-216).
}

void FMCBeaconScreen::Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY, TFunctionRef<FString(const FString& Key)> Translate, TFunctionRef<int32(const FString& Name)> ItemId) const
{
	// extractBackground: beacon.png blitted at (leftPos, topPos), 230x219 from a 256x256 texture (BeaconScreen.java:123-127, image size :46).
	L.Texture(TEXT("textures/gui/container/beacon.png"), Left, Top, 0, 0, 230, 219, 256, 256);
	// Decoration items over the payment row (BeaconScreen.java:128-132): x = +20, +41, +41+22, +42+44, +42+66, all at topPos+109.
	L.Item(ItemId(TEXT("netherite_ingot")), Left + 20, Top + 109);
	L.Item(ItemId(TEXT("emerald")), Left + 41, Top + 109);
	L.Item(ItemId(TEXT("diamond")), Left + 41 + 22, Top + 109);
	L.Item(ItemId(TEXT("gold_ingot")), Left + 42 + 44, Top + 109);
	L.Item(ItemId(TEXT("iron_ingot")), Left + 42 + 66, Top + 109);

	// Widgets draw after the background (Screen.java:118-124) in addRenderableWidget order; all buttons are 22x22 (BeaconScreen.java:234,238).
	const auto InRect = [MouseX, MouseY](int32 X, int32 Y) { return MouseX >= X && MouseX < X + 22 && MouseY >= Y && MouseY < Y + 22; };
	int32 HoverBtn = -1; // hovered widget for the tooltip below: 0-5 power, 6 upgrade, 7 confirm, 8 cancel.

	// Six tier power buttons (BeaconScreen.java:68-93); updateStatus runs every tick (containerTick :105-114):
	// active = tier < levels (:218-222), selected = effect equals the primary/secondary slot (:221).
	for (int32 i = 0; i < 6; ++i)
	{
		const int32 Bx = Left + MCBeaconBtnX[i], By = Top + MCBeaconBtnY[i], Eff = MCBeaconBtnEff[i];
		const bool bActive = MCBeaconEffectTier(Eff) < Levels;
		const bool bIsPrimary = i < 5; // tiers 0-2 buttons are primary candidates (:74-76); the tier-3 effect button is a secondary candidate (:88-90).
		const bool bSelected = Eff == (bIsPrimary ? Primary : Secondary);
		const bool bHover = InRect(Bx, By);
		if (bHover) { HoverBtn = i; MCGui_RequestCursor(bActive ? EMCCursor::PointingHand : EMCCursor::NotAllowed); } // handleCursor (AB:34, AW:77-81): active = tier < levels (:218-222) -> hand, else not allowed.
		L.Sprite(MCBeaconButtonSprite(bActive, bSelected, bHover), Bx, By, 22, 22); // extractContents blit at (x, y, width, height) (:254).
		MCBeaconEffectIcon(L, Eff, Bx, By);
	}

	// Upgrade button: shows the primary effect with isPrimary=false, tier=3 (BeaconScreen.java:290-293,300-309); drawn only while primary != null (:99,302-303).
	// x = Left + 167 + (count-1)*24 - totalWidth/2 = Left + 168, y = Top + 47 (:83-84,96-98).
	if (Primary != -1)
	{
		const int32 Bx = Left + 168, By = Top + 47;
		const bool bActive = 3 < Levels;                 // super.updateStatus: active = tier < levels (:218-222,305).
		const bool bSelected = Primary == Secondary;     // selected = effect(=primary).equals(secondary) (:221,292).
		const bool bHover = InRect(Bx, By);
		if (bHover) { HoverBtn = 6; MCGui_RequestCursor(bActive ? EMCCursor::PointingHand : EMCCursor::NotAllowed); } // handleCursor (AB:34, AW:77-81): visible here, active = 3 < levels (:218-222,305).
		L.Sprite(MCBeaconButtonSprite(bActive, bSelected, bHover), Bx, By, 22, 22);
		MCBeaconEffectIcon(L, Primary, Bx, By);
	}

	// Confirm at (Left+164, Top+107), cancel at (Left+190, Top+107) (BeaconScreen.java:101-102); icons at (+2,+2) 18x18 (:284-287).
	// Confirm active = hasPayment && primary != null (:167-170); cancel's updateStatus is empty so it stays active (AbstractWidget.java:37, BeaconScreen.java:149-151).
	{
		const int32 Cx = Left + 164, Cy = Top + 107;
		const bool bHover = InRect(Cx, Cy);
		if (bHover) { HoverBtn = 7; MCGui_RequestCursor(CanConfirm() ? EMCCursor::PointingHand : EMCCursor::NotAllowed); } // handleCursor (AB:34, AW:77-81): confirm active = hasPayment && primary != null (:167-170).
		L.Sprite(MCBeaconButtonSprite(CanConfirm(), false, bHover), Cx, Cy, 22, 22); // selected stays false for the sprite buttons (:230-232).
		L.Sprite(TEXT("container/beacon/confirm"), Cx + 2, Cy + 2, 18, 18);          // CONFIRM_SPRITE (:37,154-157,286).
	}
	{
		const int32 Xx = Left + 190, Yy = Top + 107;
		const bool bHover = InRect(Xx, Yy);
		if (bHover) { HoverBtn = 8; MCGui_RequestCursor(EMCCursor::PointingHand); } // handleCursor (AB:34, AW:77-81): cancel updateStatus is empty, stays active (:149-151, AW:37) -> hand.
		L.Sprite(MCBeaconButtonSprite(true, false, bHover), Xx, Yy, 22, 22);
		L.Sprite(TEXT("container/beacon/cancel"), Xx + 2, Yy + 2, 18, 18); // CANCEL_SPRITE (:38,139-142,286).
	}

	// extractLabels override with NO super call — no title or inventory label on this screen (BeaconScreen.java:116-120):
	// two centred effect labels under pose translate(leftPos, topPos) (AbstractContainerScreen.java:186-195), colour -2039584, shadow (GuiGraphicsExtractor centeredText).
	L.OX = Left; L.OY = Top;
	L.Centered(MCPlainText(Translate(TEXT("block.minecraft.beacon.primary"))), 62, 10, -2039584);   // PRIMARY_EFFECT_LABEL (:39,118).
	L.Centered(MCPlainText(Translate(TEXT("block.minecraft.beacon.secondary"))), 169, 10, -2039584); // SECONDARY_EFFECT_LABEL (:40,119).
	L.OX = 0; L.OY = 0;

	// Hovered widget tooltip, emitted last like the deferred tooltip pass (Screen.java:118-124). It shows whenever the widget is hovered,
	// active or not (WidgetTooltipHolder.java:41-66); Tooltip.create(component) positions with MenuTooltipPositioner on the widget rect (:70-78).
	if (HoverBtn >= 0)
	{
		FString Line;
		int32 RX = 0, RY = 0; // widget rect (AbstractWidget.java:317-319).
		if (HoverBtn < 6)
		{
			RX = Left + MCBeaconBtnX[HoverBtn]; RY = Top + MCBeaconBtnY[HoverBtn];
			const FMCEffectInfo* Info = MCEffect_Info(MCBeaconBtnEff[HoverBtn]);
			if (Info) { Line = Translate(FString::Printf(TEXT("effect.minecraft.%s"), Info->Name)); } // descriptionId = "effect.minecraft.<name>" (MobEffect.java:117-128; BeaconScreen.java:187-195).
		}
		else if (HoverBtn == 6)
		{
			RX = Left + 168; RY = Top + 47;
			const FMCEffectInfo* Info = MCEffect_Info(Primary != -1 ? Primary : 0); // the hidden button still carries the dummy SPEED effect (BeaconScreen.java:95,183).
			if (Info) { Line = Translate(FString::Printf(TEXT("effect.minecraft.%s"), Info->Name)) + TEXT(" II"); } // append(" II") (:295-298).
		}
		else if (HoverBtn == 7) { RX = Left + 164; RY = Top + 107; Line = Translate(TEXT("gui.done")); }  // GUI_DONE label tooltip (CommonComponents.java:10; BeaconScreen.java:156,277-282).
		else { RX = Left + 190; RY = Top + 107; Line = Translate(TEXT("gui.cancel")); }                    // GUI_CANCEL label tooltip (CommonComponents.java:11; BeaconScreen.java:141,277-282).
		if (!Line.IsEmpty())
		{
			const FMCRichText T = MCPlainText(Line);
			const int32 TW = L.WidthOf(T);
			const int32 TH = 10 - 2; // one line of height 10, tempHeight starts at -2 (GuiGraphicsExtractor.java:1243-1258).
			const int32 GuiW = GMCScr.LastGuiW, GuiH = GMCScr.LastGuiH; // guiWidth()/guiHeight() fed to the positioner (GuiGraphicsExtractor.java:1259).
			// MenuTooltipPositioner.positionTooltip (MenuTooltipPositioner.java:19-37) with xo,yo = mouse (WidgetTooltipHolder.java:55-65).
			int32 PX = MouseX + 12; // result = (x + MOUSE_OFFSET_X, y) (:10,21).
			int32 PY = MouseY;
			if (PX + TW > GuiW - 5) { PX = FMath::Max(MouseX - 12 - TW, 9); } // right-edge overflow (MARGIN=5) (:22-24).
			PY += 3; // (:26).
			auto GetOffset = [](int32 My, int32 Wy, int32 Wh) { return FMath::RoundToInt(FMath::Lerp((float)(Wh - 3), 5.0f, (float)FMath::Min(FMath::Abs(My - Wy), Wh) / (float)Wh)); }; // (:39-42).
			const int32 LowestY = (RY + 22) + 3 + GetOffset(0, 0, 22); // rect.bottom() + 3 + getOffset(0, 0, rectHeight) (:28).
			if (LowestY + (TH + 3 + 3) <= GuiH - 5) { PY += GetOffset(PY, RY, 22); } // fits: push below the widget (:29-31).
			else { PY -= (TH + 3 + 3 + GetOffset(PY, RY + 22, 22)); }                 // otherwise flip above (:32-34).
			// TooltipRenderUtil.extractTooltipBackground: background then frame at (x-12, y-12), stretched to (w+24, h+24) (TooltipRenderUtil.java:19-28).
			L.SpriteRegion(TEXT("tooltip/background"), 100, 100, 0, 0, PX - 12, PY - 12, TW + 24, TH + 24);
			L.SpriteRegion(TEXT("tooltip/frame"), 100, 100, 0, 0, PX - 12, PY - 12, TW + 24, TH + 24);
			// Text lines at (x, y), colour -1 with shadow (GuiGraphicsExtractor.java:1262-1270; ClientTextTooltip.java:16-27).
			L.String(T, PX, PY, -1);
		}
	}
}

FMCBeaconScreen::EHit FMCBeaconScreen::Hit(int32 Left, int32 Top, double MouseX, double MouseY, int32& OutEffect) const
{
	// Click dispatch: the screen picks the first child whose isMouseOver = active && plain rect && mouse input (ContainerEventHandler.java:38-46,
	// AbstractWidget.java:172-175,321-323), children in addRenderableWidget order (BeaconScreen.java:66-102); inactive widgets are not hit (AbstractWidget.java:121-125).
	OutEffect = -1;
	const auto InRect = [MouseX, MouseY](int32 X, int32 Y) { return MouseX >= (double)X && MouseX < (double)X + 22 && MouseY >= (double)Y && MouseY < (double)Y + 22; };
	for (int32 i = 0; i < 6; ++i)
	{
		if (!InRect(Left + MCBeaconBtnX[i], Top + MCBeaconBtnY[i])) { continue; }
		if (MCBeaconEffectTier(MCBeaconBtnEff[i]) >= Levels) { continue; } // active = tier < levels (BeaconScreen.java:218-222).
		OutEffect = MCBeaconBtnEff[i];
		return i < 5 ? EHit::Primary : EHit::Secondary; // tiers 0-2 are primary candidates (:74-76), the tier-3 button is secondary (:88-90).
	}
	// Upgrade at (Left+168, Top+47) (:96-98). Visible only while primary != null (:99,302-308); while hidden it keeps active=true
	// (AbstractWidget.java:37 default; the hidden branch never calls super.updateStatus, BeaconScreen.java:306-308) and still carries the dummy SPEED effect (:95).
	if (InRect(Left + 168, Top + 47))
	{
		if (Primary != -1)
		{
			if (3 >= Levels) { return EHit::None; } // active = tier(3) < levels (:218-222,305).
			OutEffect = Primary;                    // updateStatus sets the effect to the primary (:304).
		}
		else { return EHit::None; } // invisible without a primary effect: not clickable (BeaconUpgradePowerButton.updateStatus)
		return EHit::Upgrade;
	}
	if (InRect(Left + 164, Top + 107)) // confirm button (:101).
	{
		if (!CanConfirm()) { return EHit::None; } // active = hasPayment && primary != null (:167-170).
		OutEffect = Primary;
		return EHit::Confirm;
	}
	if (InRect(Left + 190, Top + 107)) // cancel button (:102); updateStatus is empty so it is always active (:149-151).
	{
		return EHit::Cancel;
	}
	return EHit::None;
}

void FMCBeaconScreen::Click(EHit H, int32 Effect)
{
	// onPress logic per button; the active gates ran in Hit (AbstractWidget.java:121-125), re-checked here so a stray Click is inert too.
	switch (H)
	{
	case EHit::Primary:
		// BeaconPowerButton.onPress with isPrimary=true (BeaconScreen.java:197-211,74-76).
		if (MCBeaconEffectTier(Effect) >= Levels) { break; }        // active = tier < levels (:218-222).
		if (Effect == Primary) { break; }                           // isSelected() gate (:199,221).
		Primary = Effect;                                           // primary = effect (:200-201).
		if (Secondary != Effect) { Secondary = -1; }                // a secondary equal to the new primary is kept, any other is cleared to null (:202-204).
		break;
	case EHit::Secondary:
		// Same onPress with isPrimary=false (BeaconScreen.java:197-211,88-90): the else branch.
		if (MCBeaconEffectTier(Effect) >= Levels) { break; }
		if (Effect == Secondary) { break; }                         // isSelected() gate (:199,221).
		Secondary = Effect;                                         // secondary = effect (:205-206).
		break;
	case EHit::Upgrade:
		// BeaconUpgradePowerButton: isPrimary=false, tier=3 (BeaconScreen.java:290-293); effect is the primary while visible (:304), the dummy SPEED while hidden (:95).
		if (Primary != -1 && 3 >= Levels) { break; }                // active = tier < levels (:218-222,305).
		if (Primary != -1 && Effect == Secondary) { break; }        // selected = primary.equals(secondary) (:221); hidden buttons keep selected=false (:230-232,306-308).
		Secondary = Effect;                                         // onPress else branch: secondary = effect (:205-206).
		break;
	case EHit::Confirm:
		// BeaconConfirmButton.onPress (BeaconScreen.java:159-165): send ServerboundSetBeaconPacket(primary, secondary), then close — the orchestrator
		// sends the packet; latch the client selection into the server fields for it (wire encoding BeaconMenu.java:128-130: null -> 0, else registry id + 1).
		if (!CanConfirm()) { break; } // active = hasPayment && primary != null (:167-170).
		ServerPrimary = Primary;
		ServerSecondary = Secondary;
		break;
	case EHit::Cancel:
		// BeaconCancelButton.onPress closes the container (BeaconScreen.java:144-147); the orchestrator closes, no state change here.
		break;
	default:
		break;
	}
}

bool FMCBeaconScreen::CanConfirm() const
{
	// Confirm button active state = menu.hasPayment() && primary != null (BeaconScreen.java:167-170).
	return bHasPayment && Primary != -1;
}