// MCTabScore.cpp — Q43: player list score column. Citations: PlayerTabOverlay.java (PT), Mth.java (MTH), ARGB.java (ARGB) under mc264src.
#include "Gui/MCTabScore.h"
#include "Gui/MCTooltip.h" // MCLang en_us table (Gui/MCTooltip.h:27)

// Math.floorDiv for ints (MTH:132-134, used by Mth.positiveCeilDiv MTH:687-689); exact over the int range via double.
static int32 MCFloorDiv(int32 A, int32 B)
{
	return FMath::FloorToInt((double)A / (double)B);
}

// Java Float.toString(hearts) (PT:303) for hearts = score / 2.0F (PT:297): always a whole or half value, printed with ".0"/".5".
static FString MCFloatHalfString(int32 Score)
{
	const int32 AbsScore = FMath::Abs(Score);
	return FString::Printf(TEXT("%s%d.%d"), Score < 0 ? TEXT("-") : TEXT(""), AbsScore / 2, (AbsScore % 2) == 0 ? 0 : 5);
}

// PT.extractTablistHearts (:286-336): hearts column, or hp text when hearts are too narrow.
static void MCDrawTabHearts(FMCGuiList& L, int32 Yo, int32 Left, int32 Right, int32 Score, const FGuid& PlayerId, TMap<FGuid, FMCTabHealth>& HealthStates, int32 GuiTicks)
{
	// :287 healthStates.computeIfAbsent(profileId
	FMCTabHealth* Health = HealthStates.Find(PlayerId);
	if (!Health) { Health = &HealthStates.Add(PlayerId); Health->Init(Score); } // :360-364 ctor
	Health->Update(Score, GuiTicks); // :288 health.update(score, hud.getGuiTicks())
	const int32 FullHearts = -MCFloorDiv(-FMath::Max(Score, Health->DisplayedValue), 2); // :289 Mth.positiveCeilDiv(max(score, displayedValue), 2) (MTH:687-689)
	const int32 HeartsToRender = FMath::Max(Score, FMath::Max(Health->DisplayedValue, 20)) / 2; // :290 Java int division truncates toward zero
	const bool bBlink = Health->IsBlinking(GuiTicks); // :291 health.isBlinking(hud.getGuiTicks())
	if (FullHearts > 0) // :292
	{
		const int32 WidthPerHeart = FMath::FloorToInt(FMath::Min((float)(Right - Left - 4) / HeartsToRender, 9.0f)); // :293 Mth.floor(Math.min(...)) (MTH:68-70), (int)float cast of Right-Left-4 then float division
		if (WidthPerHeart <= 3) // :294 too narrow for hearts: hp text instead
		{
			const float Pct = FMath::Clamp((float)Score / 20.0f, 0.0f, 1.0f); // :295 Math.clamp(score / 20.0F, 0.0F, 1.0F)
			const int32 Color = ((int32)((1.0f - Pct) * 255.0f) << 16) | ((int32)(Pct * 255.0f) << 8); // :296 (int) casts truncate, red<<16 | green<<8
			const int32 Opaque = Color | (int32)0xFF000000; // :306 ARGB.opaque(color) = color | 0xFF000000 (ARGB:276-278)
			FString HpStr = MCLang(TEXT("multiplayer.player.list.hp")); // :298 Component.translatable("multiplayer.player.list.hp", hearts), en_us "%shp" (MCLang.generated.h:6327)
			HpStr.ReplaceInline(TEXT("%s"), *MCFloatHalfString(Score)); // :298 translatable argument hearts = score / 2.0F
			const FMCRichText HpText = MCPlainText(HpStr);
			FMCRichText Text;
			if (Right - L.WidthOf(HpText) >= Left) Text = HpText; // :300-301 right - font.width(hpText) >= left
			else Text = MCPlainText(MCFloatHalfString(Score)); // :302-303 else Component.literal(Float.toString(hearts))
			L.String(Text, (Right + Left - L.WidthOf(Text)) / 2, Yo, Opaque); // :306 graphics.text(font, text, (right + left - font.width(text)) / 2, yo, ARGB.opaque(color)), int division truncates
		}
		else // :307-334 heart sprites
		{
			const TCHAR* ContainerSprite = bBlink ? TEXT("hud/heart/container_blinking") : TEXT("hud/heart/container"); // :308 (PT:47-48)
			for (int32 Heart = FullHearts; Heart < HeartsToRender; Heart++) // :310-312 empty containers up to heartsToRender
				L.Sprite(ContainerSprite, Left + Heart * WidthPerHeart, Yo, 9, 9); // :311 blitSprite(TEXTURED, sprite, left + heart * widthPerHeart, yo, 9, 9)
			for (int32 Heart = 0; Heart < FullHearts; Heart++) // :314-333 filled containers
			{
				L.Sprite(ContainerSprite, Left + Heart * WidthPerHeart, Yo, 9, 9); // :315
				if (bBlink) // :316-324
				{
					if (Heart * 2 + 1 < Health->DisplayedValue) // :317-319
						L.Sprite(TEXT("hud/heart/full_blinking"), Left + Heart * WidthPerHeart, Yo, 9, 9); // :318 (PT:49)
					if (Heart * 2 + 1 == Health->DisplayedValue) // :321-323
						L.Sprite(TEXT("hud/heart/half_blinking"), Left + Heart * WidthPerHeart, Yo, 9, 9); // :322 (PT:50)
				}
				if (Heart * 2 + 1 < Score) // :326-328 full heart, absorbing (golden) from heart index 10 on
					L.Sprite(Heart >= 10 ? TEXT("hud/heart/absorbing_full_blinking") : TEXT("hud/heart/full"), Left + Heart * WidthPerHeart, Yo, 9, 9); // :327 (PT:51, :52)
				if (Heart * 2 + 1 == Score) // :330-332
					L.Sprite(Heart >= 10 ? TEXT("hud/heart/absorbing_half_blinking") : TEXT("hud/heart/half"), Left + Heart * WidthPerHeart, Yo, 9, 9); // :331 (PT:53, :54)
			}
		}
	}
}

// PT.extractContents (:111-170): maxScoreWidth accumulates per player at :140 (non-HEARTS objectives only), widthForScore at :161-170.
void MCTabScore_Width(bool bHasObjective, bool bRenderTypeHearts, int32 SpacerWidth, const TArray<int32>& PlayerScoreWidths, int32& OutMaxScoreWidth, int32& OutWidthForScore)
{
	OutMaxScoreWidth = 0; // :118 maxScoreWidth = 0
	if (!bHasObjective) // :168-169 displayObjective == null -> widthForScore = 0 (no player contributes at :126-142 either)
	{
		OutWidthForScore = 0;
		return;
	}
	if (!bRenderTypeHearts) // :133 renderType != HEARTS: formatted score widths feed maxScoreWidth
	{
		for (int32 i = 0; i < PlayerScoreWidths.Num(); ++i) // :120-145 per player, playerScoreWidth = font.width(formattedScore) (:137), 0 when scoreInfo == null (:134-138)
			OutMaxScoreWidth = FMath::Max(OutMaxScoreWidth, PlayerScoreWidths[i] > 0 ? SpacerWidth + PlayerScoreWidths[i] : 0); // :140, spacerWidth = font.width(" ") (:116)
	}
	OutWidthForScore = bRenderTypeHearts ? 90 : OutMaxScoreWidth; // :163-167 HEARTS -> 90, else maxScoreWidth
}

// PT.extractTablistScore (:270-284): HEARTS render type draws hearts, anything else draws the formatted score right-aligned.
void MCTabScore_Draw(FMCGuiList& L, int32 Yo, int32 Left, int32 Right, int32 Score, const FMCRichText& FormattedScore, bool bHasFormattedScore, int32 ScoreWidth, bool bRenderTypeHearts, const FGuid& PlayerId, TMap<FGuid, FMCTabHealth>& HealthStates, int32 GuiTicks)
{
	if (bRenderTypeHearts) MCDrawTabHearts(L, Yo, Left, Right, Score, PlayerId, HealthStates, GuiTicks); // :279-280 extractTablistHearts(yo, left, right, profileId, graphics, entry.score)
	else if (bHasFormattedScore) L.String(FormattedScore, Right - ScoreWidth, Yo, -1); // :281-282 entry.formattedScore != null: graphics.text(font, formattedScore, right - scoreWidth, yo, -1)
}