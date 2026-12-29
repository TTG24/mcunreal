#include "Gui/MCEffectIcons.h"
#include "Gui/MCTooltip.h"      // MCLang: effect display names, enchantment.level.N, effect.duration.infinite
#include "Gui/MCTooltipBox.h"   // MCTooltip_Draw: the deferred tooltip box (setTooltipForNextFrame, EffectsInInventory.java:120)
#include "Net/MCProtocol.h"     // GMC264TickRateManager: the level tickrate the duration format divides by (EffectsInInventory.java:70)
#include <cmath>

// The effect table: registration order of CM/world/effect/MobEffects.java, names from MobEffectIds.java createKey, category/color from the MobEffect constructor.
static const FMCEffectInfo MCEffectTable[] = {
	{ TEXT("speed"), true, 3402751 },               // MobEffects.java:16-18 BENEFICIAL
	{ TEXT("slowness"), false, 9154528 },           // MobEffects.java:21-23 HARMFUL
	{ TEXT("haste"), true, 14270531 },              // MobEffects.java:28-30 BENEFICIAL
	{ TEXT("mining_fatigue"), false, 4866583 },     // MobEffects.java:33-35 HARMFUL
	{ TEXT("strength"), true, 16762624 },           // MobEffects.java:40-42 BENEFICIAL
	{ TEXT("instant_health"), true, 16262179 },     // MobEffects.java:45-46 BENEFICIAL
	{ TEXT("instant_damage"), false, 11101546 },    // MobEffects.java:48-49 HARMFUL
	{ TEXT("jump_boost"), true, 16646020 },         // MobEffects.java:51-53 BENEFICIAL
	{ TEXT("nausea"), false, 5578058 },             // MobEffects.java:56 HARMFUL
	{ TEXT("regeneration"), true, 13458603 },       // MobEffects.java:57 BENEFICIAL
	{ TEXT("resistance"), true, 9520880 },          // MobEffects.java:58 BENEFICIAL
	{ TEXT("fire_resistance"), true, 16750848 },    // MobEffects.java:59 BENEFICIAL
	{ TEXT("water_breathing"), true, 10017472 },    // MobEffects.java:60 BENEFICIAL
	{ TEXT("invisibility"), true, 16185078 },       // MobEffects.java:61-63 BENEFICIAL
	{ TEXT("blindness"), false, 2039587 },          // MobEffects.java:71 HARMFUL
	{ TEXT("night_vision"), true, 12779366 },       // MobEffects.java:72 BENEFICIAL
	{ TEXT("hunger"), false, 5797459 },             // MobEffects.java:73 HARMFUL
	{ TEXT("weakness"), false, 4738376 },           // MobEffects.java:74-76 HARMFUL
	{ TEXT("poison"), false, 8889187 },             // MobEffects.java:79 HARMFUL
	{ TEXT("wither"), false, 7561558 },             // MobEffects.java:80 HARMFUL
	{ TEXT("health_boost"), true, 16284963 },       // MobEffects.java:81-83 BENEFICIAL
	{ TEXT("absorption"), true, 2445989 },          // MobEffects.java:86-88 BENEFICIAL
	{ TEXT("saturation"), true, 16262179 },         // MobEffects.java:91 BENEFICIAL
	{ TEXT("glowing"), false, 9740385 },            // MobEffects.java:92 NEUTRAL (isBeneficial is category == BENEFICIAL, MobEffect.java:181)
	{ TEXT("levitation"), false, 13565951 },        // MobEffects.java:93 HARMFUL
	{ TEXT("luck"), true, 5882118 },                // MobEffects.java:94-96 BENEFICIAL
	{ TEXT("unluck"), false, 12624973 },            // MobEffects.java:99-101 HARMFUL
	{ TEXT("slow_falling"), true, 15978425 },       // MobEffects.java:104 BENEFICIAL
	{ TEXT("conduit_power"), true, 1950417 },       // MobEffects.java:105 BENEFICIAL
	{ TEXT("dolphins_grace"), true, 8954814 },      // MobEffects.java:106 BENEFICIAL
	{ TEXT("bad_omen"), false, 745784 },            // MobEffects.java:107-108 NEUTRAL
	{ TEXT("hero_of_the_village"), true, 4521796 }, // MobEffects.java:110 BENEFICIAL
	{ TEXT("darkness"), false, 2696993 },           // MobEffects.java:111 HARMFUL
	{ TEXT("trial_omen"), false, 1484454 },         // MobEffects.java:112-113 NEUTRAL
	{ TEXT("raid_omen"), false, 14565464 },         // MobEffects.java:115-117 NEUTRAL
	{ TEXT("wind_charged"), false, 12438015 },      // MobEffects.java:119 HARMFUL
	{ TEXT("weaving"), false, 7891290 },            // MobEffects.java:120-121 HARMFUL
	{ TEXT("oozing"), false, 10092451 },            // MobEffects.java:123 HARMFUL
	{ TEXT("infested"), false, 9214860 },           // MobEffects.java:124-125 HARMFUL
	{ TEXT("breath_of_the_nautilus"), true, 65518 },// MobEffects.java:127-128 BENEFICIAL
	{ TEXT("freezing"), false, 10415854 },          // MobEffects.java:130-131 HARMFUL
};

const FMCEffectInfo* MCEffect_Info(int32 Id)
{
	return (Id >= 0 && Id < (int32)UE_ARRAY_COUNT(MCEffectTable)) ? &MCEffectTable[Id] : nullptr;
}

static int32 MCIntCompare(int32 A, int32 B) { return A < B ? -1 : (A > B ? 1 : 0); } // java.lang.Integer.compare
static int32 MCBoolCompareFalseFirst(bool A, bool B) { return A == B ? 0 : (A ? 1 : -1); } // ComparisonChain.compareFalseFirst: false sorted before true (MobEffectInstance.java:344-345)

// Mth.cos (Mth.java:60-62): SIN table lookup, SIN[i] = (float)Math.sin(i / 10430.378350470453) with pinned quarter values (Mth.java:36-43).
static float MCMthCos(double I)
{
	static float SIN[65536];
	static bool bInit = false;
	if (!bInit)
	{
		for (int32 i = 0; i < 65536; ++i) SIN[i] = (float)std::sin(i / 10430.378350470453); // Mth.java:38
		SIN[0] = 0.0F; SIN[16384] = 1.0F; SIN[32768] = 0.0F; SIN[49152] = -1.0F; // Mth.java:40-42
		bInit = true;
	}
	double M = (I >= 0.0 ? I : -I) * 10430.378350470453 + 16384.0 + 0.5; // both branches of Mth.cos use the same expression on i (Mth.java:61)
	int64 Idx = (int64)M & 65535; // (int)((long)(...) & 65535L), Mth.java:61; (long) cast truncates, M is always >= 16384.5
	return SIN[Idx];
}

static int32 MCMthFloor(float V) { return (int32)std::floor(V); } // Mth.floor (Mth.java:68-70)

// MobEffectInstance.compareTo (MobEffectInstance.java:340-350), ComparisonChain semantics: first non-zero comparison wins.
static int32 MCEffect_Compare(const FMCEffectView& A, const FMCEffectView& B)
{
	const FMCEffectInfo* IA = MCEffect_Info(A.Id);
	const FMCEffectInfo* IB = MCEffect_Info(B.Id);
	int32 CA = IA ? IA->Color : 0, CB = IB ? IB->Color : 0;
	if ((A.Duration <= 32147 || B.Duration <= 32147) && (!A.bAmbient || !B.bAmbient))
	{
		int32 R = MCBoolCompareFalseFirst(A.bAmbient, B.bAmbient); // MobEffectInstance.java:344
		if (!R) R = MCBoolCompareFalseFirst(A.Duration == -1, B.Duration == -1); // compareFalseFirst(isInfiniteDuration...) (MobEffectInstance.java:345)
		if (!R) R = MCIntCompare(A.Duration, B.Duration); // (MobEffectInstance.java:346)
		if (!R) R = MCIntCompare(CA, CB); // getColor (MobEffectInstance.java:347)
		return R;
	}
	int32 R = MCBoolCompareFalseFirst(A.bAmbient, B.bAmbient); // MobEffectInstance.java:349
	if (!R) R = MCIntCompare(CA, CB); // getColor (MobEffectInstance.java:349)
	return R;
}

void MCEffects_Draw(FMCGuiList& L, TArray<FMCEffectView> Effects, int32 GuiW, bool bDemo)
{
	// Ordering.natural().reverse().sortedCopy (Hud.java:486): stable sort, descending by compareTo; equal elements keep input order.
	const int32 N = Effects.Num();
	for (int32 i = 1; i < N; ++i)
	{
		FMCEffectView V = Effects[i];
		int32 j = i - 1;
		while (j >= 0 && MCEffect_Compare(Effects[j], V) < 0) { Effects[j + 1] = Effects[j]; --j; } // insertion sort, stable for the reversed comparator
		Effects[j + 1] = V;
	}

	int32 BeneficialCount = 0, HarmfulCount = 0; // Hud.java:484-485
	for (const FMCEffectView& E : Effects)
	{
		if (!E.bShowIcon) continue; // instance.showIcon() (Hud.java:489)
		const FMCEffectInfo* Info = MCEffect_Info(E.Id);
		int32 X = GuiW; // Hud.java:490
		int32 Y = 1; // Hud.java:491
		if (bDemo) Y += 15; // minecraft.isDemo() (Hud.java:492-494)
		if (Info && Info->bBeneficial) // ((MobEffect)effect.value()).isBeneficial() (Hud.java:496)
		{
			BeneficialCount++;
			X -= 25 * BeneficialCount; // Hud.java:497-498
		}
		else
		{
			HarmfulCount++;
			X -= 25 * HarmfulCount; // Hud.java:500-501
			Y += 26; // Hud.java:502
		}

		float Alpha = 1.0F; // Hud.java:505
		if (E.bAmbient)
		{
			L.Sprite(TEXT("hud/effect_background_ambient"), X, Y, 24, 24); // EFFECT_BACKGROUND_AMBIENT_SPRITE (Hud.java:92, 507)
		}
		else
		{
			L.Sprite(TEXT("hud/effect_background"), X, Y, 24, 24); // EFFECT_BACKGROUND_SPRITE (Hud.java:93, 509)
			if (E.Duration != -1 && E.Duration <= 200) // instance.endsWithin(200) (Hud.java:512, MobEffectInstance.java:185-187)
			{
				int32 Remaining = E.Duration; // instance.getDuration() (Hud.java:513)
				int32 UsedSeconds = 10 - Remaining / 20; // int division truncates toward zero (Hud.java:514)
				float A1 = FMath::Clamp((float)Remaining / 10.0F / 5.0F * 0.5F, 0.0F, 0.5F); // Math.clamp(remainingDuration / 10.0F / 5.0F * 0.5F, ...) (Hud.java:515-516)
				float A2 = FMath::Clamp((float)UsedSeconds / 10.0F * 0.25F, 0.0F, 0.25F); // Math.clamp(usedSeconds / 10.0F * 0.25F, ...) (Hud.java:516)
				Alpha = A1 + MCMthCos((double)((float)Remaining * 3.1415927F / 5.0F)) * A2; // Mth.cos(remainingDuration * (float) Math.PI / 5.0F), float math then widened to double (Hud.java:516)
				Alpha = FMath::Clamp(Alpha, 0.0F, 1.0F); // Math.clamp(alpha, 0.0F, 1.0F) (Hud.java:517)
			}
		}

		int32 IconColor = (MCMthFloor(Alpha * 255.0F) << 24) | 16777215; // ARGB.white(alpha) = as8BitChannel(alpha) << 24 | 16777215, as8BitChannel = Mth.floor(value * 255.0F) (ARGB.java:292-294, 39-41)
		FString SpriteId = Info ? FString::Printf(TEXT("mob_effect/%s"), Info->Name) : FString(TEXT("missingno")); // getMobEffectSprite: id.withPrefix("mob_effect/") (Hud.java:525-527), MissingTextureAtlasSprite fallback
		L.Sprite(SpriteId, X + 3, Y + 3, 18, 18, IconColor); // blitSprite(..., x + 3, y + 3, 18, 18, ARGB.white(alpha)) (Hud.java:519)
	}
}

// StringUtil.formatTickDuration (StringUtil.java:14-21); MobEffectUtil.formatDuration receives the level tickrate (MobEffectUtil.java:16-22),
// EffectsInInventory.java:70 passes minecraft.level.tickRateManager().tickrate() — the GMC264TickRateManager replica (MCProtocol.h:386-388), not a fixed 20.
static FString MCEI_FormatDuration(int32 Ticks)
{
	const int32 Seconds = FMath::FloorToInt32((float)Ticks / GMC264TickRateManager.TickRate); // Mth.floor(ticks / tickrate), float division then floor (StringUtil.java:15)
	int32 Minutes = Seconds / 60; // int division truncates (StringUtil.java:16)
	const int32 SecRem = Seconds % 60; // seconds %= 60 (StringUtil.java:17)
	const int32 Hours = Minutes / 60; // (StringUtil.java:18)
	Minutes %= 60; // (StringUtil.java:19)
	return Hours > 0
		? FString::Printf(TEXT("%02d:%02d:%02d"), Hours, Minutes, SecRem) // String.format("%02d:%02d:%02d") (StringUtil.java:20)
		: FString::Printf(TEXT("%02d:%02d"), Minutes, SecRem);            // String.format("%02d:%02d") (StringUtil.java:20)
}

// ComponentRenderUtils.clipText (ComponentRenderUtils.java:38-41): substrByWidth(text, width - font.width(ELLIPSIS)) + "...".
static FMCRichText MCEI_ClipText(const FMCRichText& T, const FMCGuiList& L, int32 MaxWidth)
{
	const int32 Target = MaxWidth - L.WidthOf(MCPlainText(TEXT("..."))); // font.width(CommonComponents.ELLIPSIS), plain "..." (CRU:39)
	FMCRichText Out;
	int32 Used = 0;
	for (const FMCTextRun& Run : T)
	{
		if (Used >= Target) break; // no room for another run
		FMCRichText OneRun{ Run };
		const int32 RunWidth = L.WidthOf(OneRun);
		if (Used + RunWidth <= Target) { Out.Add(Run); Used += RunWidth; continue; } // the whole run fits
		// substrByWidth cuts inside the run: keep the longest character prefix that fits.
		FString Kept;
		for (int32 i = 0; i < Run.Text.Len(); ++i)
		{
			FMCRichText Part{ Run };
			Part[0].Text = Run.Text.Left(i + 1);
			if (Used + L.WidthOf(Part) > Target) break;
			Kept = Part[0].Text;
		}
		if (!Kept.IsEmpty()) { FMCRichText Part{ Run }; Part[0].Text = Kept; Out.Add(Part[0]); }
		break; // one clipped component, then the ellipsis (CRU:39-40)
	}
	FMCRichText Ellipsis = MCPlainText(TEXT("...")); // FormattedText.composite(clippedText, CommonComponents.ELLIPSIS) (CRU:40)
	Out.Append(Ellipsis);
	return Out;
}

// EffectsInInventory.extractRenderState + extractEffects + extractBackground + extractText + getEffectName
// (EffectsInInventory.java:45-131). X0 is already xo = leftPos + imageWidth + 2 (:46); Y0 = topPos (:64).
void MCEffects_DrawInventory(FMCGuiList& L, const TArray<FMCEffectView>& Effects, int32 X0, int32 Y0, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY)
{
	const int32 AvailableWidth = GuiW - X0; // availableWidth = screen.width - xo (:40,:47)
	const int32 N = Effects.Num();
	if (N == 0 || AvailableWidth < 32) return; // !activeEffects.isEmpty() && availableWidth >= 32 (:49)
	const int32 MaxWidth = AvailableWidth >= 120 ? AvailableWidth - 7 : 32; // maxWidth (:50)
	int32 YStep = 33; // yStep (:51)
	if (N > 5) YStep = 132 / (N - 1); // yStep = 132 / (activeEffects.size() - 1), int division truncates (:52-54)

	// Ordering.natural().sortedCopy (EffectsInInventory.java:63): stable ascending sort by MobEffectInstance.compareTo.
	TArray<FMCEffectView> Sorted = Effects;
	for (int32 i = 1; i < N; ++i)
	{
		FMCEffectView V = Sorted[i];
		int32 j = i - 1;
		while (j >= 0 && MCEffect_Compare(Sorted[j], V) > 0) { Sorted[j + 1] = Sorted[j]; --j; }
		Sorted[j + 1] = V;
	}

	int32 Y = Y0; // :64
	for (const FMCEffectView& E : Sorted)
	{
		const FMCEffectInfo* Info = MCEffect_Info(E.Id);
		// getEffectName (:124-131): display name, then SPACE + "enchantment.level.<amplifier+1>" for amplifier 1..9.
		FString EffName = Info ? MCLang(*FString::Printf(TEXT("effect.minecraft.%s"), Info->Name)) : FString(TEXT("")); // getDisplayName (MobEffect.java:117-128 descriptionId)
		if (E.Amplifier >= 1 && E.Amplifier <= 9)
			EffName += FString::Printf(TEXT(" %s"), *MCLang(*FString::Printf(TEXT("enchantment.level.%d"), E.Amplifier + 1))); // :126-127
		// MobEffectUtil.formatDuration(effect, 1.0F, tickrate) (MobEffectUtil.java:16-23): infinite -> lang, else Mth.floor(duration * 1.0F) (:21) then formatTickDuration (:22).
		const FString Duration = E.Duration == -1
			? MCLang(TEXT("effect.duration.infinite"))                                        // isInfiniteDuration = duration == -1 (MobEffectInstance.java:181-183, MobEffectUtil.java:17-19)
			: MCEI_FormatDuration(FMath::FloorToInt32((float)E.Duration * 1.0F));             // :21
		// extractBackground (:78-93): textureWidth = min(maxTextureWidth, max(nameWidth, durationWidth)), sprite 32 tall at (x0, y0).
		const int32 NameWidth = 32 + L.WidthOf(MCPlainText(EffName)) + 7;  // :88
		const int32 DurWidth = 32 + L.WidthOf(MCPlainText(Duration)) + 7;  // :89
		const int32 TexWidth = FMath::Min(MaxWidth, FMath::Max(NameWidth, DurWidth)); // :90
		L.Sprite(E.bAmbient ? TEXT("container/inventory/effect_background_ambient") : TEXT("container/inventory/effect_background"), X0, Y, TexWidth, 32); // :91, sprites :24-25
		// extractText (:95-122).
		const int32 TextX = X0 + 32, TextY = Y + 7;             // :105-106
		const int32 MaxTextWidth = TexWidth - 32 - 7;           // :107
		bool bCompact = true;                                   // :116 else branch
		FMCRichText NameText = MCPlainText(EffName);
		if (MaxTextWidth > 0)                                    // :109
		{
			const bool bShouldClip = L.WidthOf(NameText) > MaxTextWidth; // shouldClip = font.width(effectText) > maxTextWidth (:110)
			if (bShouldClip) NameText = MCEI_ClipText(NameText, L, MaxTextWidth); // clipText (:111, CRU:38-41)
			L.String(NameText, TextX, TextY, -1);                // graphics.text(font, clippedText, textX, textY, -1) (:112)
			L.String(MCPlainText(Duration), TextX, TextY + 9, -8355712); // duration at textY + 9, colour -8355712 (:113)
			bCompact = bShouldClip;                              // isCompact = shouldClip (:114)
		}
		// Compact + mouse inside (x0..x0+textureWidth, y0..y0+yStep) -> deferred tooltip List.of(effectText, duration) (:119-121).
		if (bCompact && MouseX >= X0 && MouseX <= X0 + TexWidth && MouseY >= Y && MouseY <= Y + YStep)
		{
			TArray<FMCRichText> TipLines;                       // List.of(effectText, duration) (:120); effectText is the unclipped name (:69)
			TipLines.Add(MCPlainText(EffName));
			TipLines.Add(MCPlainText(Duration));
			MCTooltip_Draw(L, GuiW, GuiH, MouseX, MouseY, TipLines, FString(), 0); // setTooltipForNextFrame plain setter -> LinesBeforeExtraSpace 0 (MCTooltipBox.h:34)
		}
		// Icon: blitSprite(TEXTURED, Hud.getMobEffectSprite(effect), x0 + 7, y0 + 7, 18, 18) — no tint here, unlike Hud.java:519 (:73).
		const FString EffSprite = Info ? FString::Printf(TEXT("mob_effect/%s"), Info->Name) : FString(TEXT("missingno")); // getMobEffectSprite (Hud.java:525-527)
		L.Sprite(EffSprite, X0 + 7, Y + 7, 18, 18); // :73
		Y += YStep; // :74
	}
}