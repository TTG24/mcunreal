// MCItemDecor.cpp — Q22: item slot decorations. Sources cited per line; see MCItemDecor.h header comment.
#include "Gui/MCItemDecor.h"
#include "Gui/MCItemProps.h"                 // Q423: MCItem_MaxStack for the bundle weight fraction (BundleContents.java:80)
#include "Gui/MCScreen.h"                    // Q423: MCScr_IsBundleItem (MCScreen.h:267)

// Q423: the 20 Hz partial tick for the screen overlays, moved out of the MCScreenWidget.cpp anonymous namespace
// (:153-156) so MCCreativeScreen.cpp / MCMerchantScreen.cpp (earlier in the unity TU) can read it too; updated in
// UMCScreenWidget::NativeTick (MCScreenWidget.cpp:329-331). Consumed by ItemCooldowns.Percent (ItemCooldowns.java:23)
// and the Hud.extractSlot pop (Hud.java:1088).
float GScrTickAcc = 0.f;
float GScrPartial = 0.f;

int32 MCArgbColor(int32 A, int32 R, int32 G, int32 B)
{
	return ((A & 0xFF) << 24) | ((R & 0xFF) << 16) | ((G & 0xFF) << 8) | (B & 0xFF); // ARGB.java:70-72
}

int32 MCArgbColorFromFloat(float A, float R, float G, float B)
{
	// ARGB.java:313-315; as8BitChannel = Mth.floor(value * 255.0F) (ARGB.java:341-343), Mth.floor(float) = (int)Math.floor (Mth.java:68-70)
	return MCArgbColor(FMath::FloorToInt(A * 255.0f), FMath::FloorToInt(R * 255.0f), FMath::FloorToInt(G * 255.0f), FMath::FloorToInt(B * 255.0f));
}

int32 MCArgbHsvToRgb(float Hue, float Saturation, float Value)
{
	// Mth.hsvToArgb (Mth.java:459-503)
	int32 H = (int32)(Hue * 6.0f) % 6;                       // Mth.java:459 (int) cast truncates toward zero, then % 6
	const float F = Hue * 6.0f - H;                          // Mth.java:460
	const float P = Value * (1.0f - Saturation);             // Mth.java:461
	const float Q = Value * (1.0f - F * Saturation);         // Mth.java:462
	const float T = Value * (1.0f - (1.0f - F) * Saturation);// Mth.java:463
	float R = 0, G = 0, B = 0;
	switch (H)                                               // Mth.java:464-497; hue in [0,1) keeps h in 0..5, Java's default throws
	{
	case 0: R = Value; G = T; B = P; break;
	case 1: R = Q; G = Value; B = P; break;
	case 2: R = P; G = Value; B = T; break;
	case 3: R = P; G = Q; B = Value; break;
	case 4: R = T; G = P; B = Value; break;
	default: R = Value; G = P; B = Q; break;                 // Mth.java:494-497 case 5
	}
	// Mth.java:502: ARGB.color(0, clamp((int)(channel * 255), 0, 255)); (int) cast truncates
	return MCArgbColor(0,
		FMath::Clamp((int32)(R * 255.0f), 0, 255),
		FMath::Clamp((int32)(G * 255.0f), 0, 255),
		FMath::Clamp((int32)(B * 255.0f), 0, 255));
}

int32 MCItemBarColor(int32 Damage, int32 MaxDamage)
{
	// Item.getBarColor (Item.java:241-245)
	const float HealthPercentage = FMath::Max(0.0f, ((float)MaxDamage - (float)Damage) / (float)MaxDamage); // :243 float division, Math.max(0.0F, ...)
	return MCArgbHsvToRgb(HealthPercentage / 3.0f, 1.0f, 1.0f); // :244 Mth.hsvToRgb(healthPercentage / 3.0F, 1.0F, 1.0F)
}

int32 MCItemBarWidth(int32 Damage, int32 MaxDamage)
{
	// Item.getBarWidth (Item.java:237-239): Math.clamp(Math.round(13.0F - damage * 13.0F / maxDamage), 0, 13)
	const float Value = 13.0f - (float)Damage * 13.0f / (float)MaxDamage; // :238 damage * 13.0F is float, / int maxDamage -> float division
	const int32 Rounded = FMath::FloorToInt(Value + 0.5f); // Java Math.round(float) = (int)Math.floor(a + 0.5F)
	return FMath::Clamp(Rounded, 0, 13);                   // :238 Math.clamp(..., 0, 13)
}

bool MCItemBundleBarVisible(int32 Num, int32 Den)
{
	return Num > 0; // BundleItem.java:153-157: weight.compareTo(Fraction.ZERO) > 0; Fraction is normalised with Den > 0
}

int32 MCItemBundleBarWidth(int32 Num, int32 Den)
{
	// BundleItem.java:159-163: Math.min(1 + Mth.mulAndTruncate(weight, 12), 13); Mth.java:780-782 numerator * factor / denominator, int division truncates
	return FMath::Min(1 + Num * 12 / Den, 13);
}

int32 MCItemBundleBarColor(int32 Num, int32 Den)
{
	// BundleItem.java:165-169: weight >= Fraction.ONE ? FULL_BAR_COLOR : BAR_COLOR; weight >= 1 <=> Num >= Den (Den > 0)
	if (Num >= Den) return MCArgbColorFromFloat(1.0f, 1.0f, 0.33f, 0.33f); // :36 FULL_BAR_COLOR = ARGB.colorFromFloat(1.0F, 1.0F, 0.33F, 0.33F)
	return MCArgbColorFromFloat(1.0f, 0.44f, 0.53f, 1.0f);                 // :37 BAR_COLOR = ARGB.colorFromFloat(1.0F, 0.44F, 0.53F, 1.0F)
}

// Q423: moved verbatim from the MCScreenWidget.cpp statics (:295-322) so the hotbar / creative / merchant / tooltip
// draw calls share one copy. Fraction add, reduced by gcd each time (org.apache.commons.lang3.math.Fraction.add :89-96).
void MCItemBundleAddFraction(int64& AN, int64& AD, int64 BN, int64 BD)
{
	AN *= BD; BN *= AD; AN += BN; AD *= BD;
	int64 A = AN < 0 ? -AN : AN, B = AD < 0 ? -AD : AD;
	while (B != 0) { const int64 T = A % B; A = B; B = T; }
	if (A > 1) { AN /= A; AD /= A; }
}

// BundleContents.getWeight (m264 BundleContents.java:73-81) + computeContentWeight (:54-71): each entry contributes
// Count * weight; a plain stack weighs Fraction(1, getMaxStackSize) (:80), a bundle entry weighs its nested weight
// + 1/16 (BUNDLE_IN_BUNDLE_WEIGHT :36, :74-77), then multiplied by count (:64).
void MCItemBundleEntryWeight(const FMCHudState::FMCBundleSlotEntry& E, int64& Num, int64& Den)
{
	if (MCScr_IsBundleItem(E.ItemId))
	{
		int64 NN = 0, ND = 1; // the nested bundle_contents sum (ZERO when the entry carries none, :73-77)
		for (const FMCHudState::FMCBundleSlotEntry& NE : E.Nested) MCItemBundleEntryWeight(NE, NN, ND);
		MCItemBundleAddFraction(NN, ND, 1, 16); // :76 nestedWeight.add(BUNDLE_IN_BUNDLE_WEIGHT)
		MCItemBundleAddFraction(Num, Den, NN * E.Count, ND); // :64 weight.add(itemWeight * count)
	}
	else
	{
		// :79-80 a non-empty bees component weighs BEEHIVE_WEIGHT = Fraction.ONE, else 1/maxStackSize
		const int64 Denom = E.bBees ? 1 : FMath::Max(1, MCItem_MaxStack(E.ItemId));
		MCItemBundleAddFraction(Num, Den, E.Count, Denom); // :64 weight.add(itemWeight * count)
	}
}

void FMCItemCooldowns::Read(FMCReader& R)
{
	// ClientboundCooldownPacket STREAM_CODEC (ClientboundCooldownPacket.java:11-13): Identifier cooldownGroup + VAR_INT duration.
	// Identifier.STREAM_CODEC = STRING_UTF8 (Identifier.java:20), so the group is one Utf string.
	FString Group = R.ReadUtf();
	const int32 Duration = R.ReadVarInt(); // ByteBufCodecs.VAR_INT, ClientboundCooldownPacket.java:12
	// ClientPacketListener.handleItemCooldown (:2001-2007): duration == 0 removes, otherwise addCooldown(group, duration).
	if (Duration == 0) { RemoveCooldown(Group); }
	else { AddCooldown(Group, Duration); }
}

void FMCItemCooldowns::Tick()
{
	TickCount++; // ItemCooldowns.java:30
	for (int32 i = Cooldowns.Num() - 1; i >= 0; --i)
		if (Cooldowns[i].EndTime <= TickCount) Cooldowns.RemoveAt(i); // ItemCooldowns.java:32-40 iterator.remove() when endTime <= tickCount
}

float FMCItemCooldowns::Percent(const FString& Group, float Partial) const
{
	const FInstance* Cooldown = Find(Group); // ItemCooldowns.java ItemCooldowns.java:20
	if (!Cooldown) return 0.0f;              // ItemCooldowns.java:26 else return 0.0F
	const float Duration = (float)(Cooldown->EndTime - Cooldown->StartTime); // :22
	const float Remaining = (float)Cooldown->EndTime - ((float)TickCount + Partial); // :23 endTime - (tickCount + a), int + float -> float
	return FMath::Clamp(Remaining / Duration, 0.0f, 1.0f); // :24 Math.clamp(remaining / duration, 0.0F, 1.0F), float division
}

void FMCItemCooldowns::AddCooldown(const FString& Group, int32 Time)
{
	// ItemCooldowns.java:56-59: cooldowns.put
	if (FInstance* Existing = Find(Group)) { Existing->StartTime = TickCount; Existing->EndTime = TickCount + Time; return; }
	FInstance New;
	New.Group = Group;
	New.StartTime = TickCount;
	New.EndTime = TickCount + Time; // ItemCooldowns.java:58 this.tickCount + time
	Cooldowns.Add(New);
}

void FMCItemCooldowns::RemoveCooldown(const FString& Group)
{
	Cooldowns.RemoveAll([&](const FInstance& I) { return I.Group == Group; }); // ItemCooldowns.java:61-64 cooldowns.remove(group)
}

void MCItemDecor_Draw(FMCGuiList& L, int32 X, int32 Y, int32 Count, int32 Damage, int32 MaxDamage, float CooldownPercent, const FString& CountText, int32 BundleNum, int32 BundleDen)
{
	if (Count <= 0) return; // GuiGraphicsExtractor.java:921 if (!itemStack.isEmpty()); the simplified signature has no stack, only Count

	// itemBar (GuiGraphicsExtractor.java:930-937)
	if (BundleDen > 0 && BundleNum > 0) // every other item passes 0/1 and keeps its damage bar. Q423: a bundle overrides the bar methods with its contents weight (BundleItem.java:153-169); Den <= 0 = not a bundle
	{
		if (MCItemBundleBarVisible(BundleNum, BundleDen)) // :931 itemStack.isBarVisible() -> BundleItem.java:153-157 weight.compareTo(ZERO) > 0
		{
			const int32 Left = X + 2;  // :932
			const int32 Top = Y + 13;  // :933
			L.Fill(Left, Top, Left + 13, Top + 2, -16777216); // :934 fill(left, top, left + 13, top + 2, -16777216) = 0xFF000000 track
			L.Fill(Left, Top, Left + MCItemBundleBarWidth(BundleNum, BundleDen), Top + 1, MCArgbOpaque(MCItemBundleBarColor(BundleNum, BundleDen))); // :935 fill(..., left + getBarWidth(), top + 1, ARGB.opaque(getBarColor()))
		}
	}
	else if (MCItemBarVisible(Damage, MaxDamage)) // :931 itemStack.isBarVisible() = Item.isBarVisible = isDamaged (Item.java:233-235, ItemStack.java:429-431)
	{
		const int32 Left = X + 2;  // :932
		const int32 Top = Y + 13;  // :933
		L.Fill(Left, Top, Left + 13, Top + 2, -16777216); // :934 fill(left, top, left + 13, top + 2, -16777216) = 0xFF000000 track
		L.Fill(Left, Top, Left + MCItemBarWidth(Damage, MaxDamage), Top + 1, MCArgbOpaque(MCItemBarColor(Damage, MaxDamage))); // :935 fill(..., left + getBarWidth(), top + 1, ARGB.opaque(getBarColor()))
	}

	// itemCooldown (GuiGraphicsExtractor.java:946-956); the percent comes from ItemCooldowns.Percent(group, partial) (ItemCooldowns.java:18-27)
	if (CooldownPercent > 0.0f) // :951 if (cooldown > 0.0F)
	{
		const int32 Top = Y + FMath::FloorToInt(16.0f * (1.0f - CooldownPercent));          // :952 y + Mth.floor(16.0F * (1.0F - cooldown)), Mth.floor(float) = (int)Math.floor (Mth.java:68-70)
		const int32 Bottom = Top + FMath::CeilToInt(16.0f * CooldownPercent);               // :953 top + Mth.ceil(16.0F * cooldown), Mth.ceil(float) = (int)Math.ceil (Mth.java:88-90)
		L.Fill(X, Top, X + 16, Bottom, (int32)0x7FFFFFFF);                                  // :954 fill(x, top, x + 16, bottom, Integer.MAX_VALUE)
	}

	// itemCount (GuiGraphicsExtractor.java:939-944)
	const bool bOverride = !CountText.IsEmpty(); // :940 overrideItemCount != null; empty FString plays the null role
	if (Count != 1 || bOverride)                 // :940 if (itemStack.getCount() != 1 || overrideItemCount != null)
	{
		const FString Amount = bOverride ? CountText : FString::FromInt(Count); // :941 String.valueOf(getCount()) or the override
		const FMCRichText Text = MCPlainText(Amount);
		L.String(Text, X + 19 - 2 - L.WidthOf(Text), Y + 6 + 3, -1, true);      // :942 text(font, amount, x + 19 - 2 - font.width(amount), y + 6 + 3, -1, true)
	}
	// The pushMatrix/popMatrix around the three (:922, :926) applies no transform of its own, so the list pose is untouched.
}