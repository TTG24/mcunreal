// MCItemDecor.h — Q22: what is drawn over an item in a slot (durability bar, cooldown overlay, count text) and the hotbar pop animation.
// Port of c264/net/minecraft/client/gui/GuiGraphicsExtractor.java itemDecorations/itemBar/itemCooldown/itemCount (:916-956),
// m264/net/minecraft/world/item/Item.java bar methods (:233-245), ItemStack.java (:519-528, isDamaged :429-431),
// BundleItem.java (:36-37, :153-169), m264/net/minecraft/world/item/ItemCooldowns.java,
// ClientboundCooldownPacket.java (:11-13, :21), ClientPacketListener.handleItemCooldown (:2001-2007), c264/net/minecraft/client/gui/Hud.java extractSlot (:1086-1104).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCHudState.h" // Q423: FMCHudState::FMCBundleSlotEntry for the shared bundle weight functions
#include "Net/MCBuffer.h"

// ARGB helpers, ported from m264/net/minecraft/util/ARGB.java.
int32 MCArgbColor(int32 A, int32 R, int32 G, int32 B);                 // ARGB.java:70-72 (alpha & 0xFF) << 24 | ...
int32 MCArgbColorFromFloat(float A, float R, float G, float B);       // ARGB.java:313-315; channel = Mth.floor(v * 255.0F), ARGB.java:341-343
inline int32 MCArgbOpaque(int32 Color) { return Color | (int32)0xFF000000; } // ARGB.java:276-278 color | 0xFF000000
int32 MCArgbHsvToRgb(float Hue, float Saturation, float Value);       // Mth.java:455-457 -> hsvToArgb :459-503

// Item.getBarColor (Item.java:241-245): healthPercentage = max(0, ((float)maxDamage - damage) / maxDamage); hsvToRgb(pct / 3, 1, 1).
int32 MCItemBarColor(int32 Damage, int32 MaxDamage);
// Item.getBarWidth (Item.java:237-239): clamp(round(13 - damage * 13.0F / maxDamage), 0, 13); Java Math.round(float) = floor(a + 0.5F).
int32 MCItemBarWidth(int32 Damage, int32 MaxDamage);
// Item.isBarVisible (Item.java:233-235) = stack.isDamaged() (ItemStack.java:429-431): damageable (MAX_DAMAGE present) and damage > 0.
inline bool MCItemBarVisible(int32 Damage, int32 MaxDamage) { return MaxDamage > 0 && Damage > 0; }

// BundleItem bar, weight given as the BundleContents weight Fraction numerator/denominator (denominator > 0).
// BundleItem.getWeightSafe (BundleItem.java:46-52): an erroneous weight reads as Fraction.ONE, so callers pass the safe weight.
bool MCItemBundleBarVisible(int32 Num, int32 Den);   // BundleItem.java:153-157 weight.compareTo(ZERO) > 0
int32 MCItemBundleBarWidth(int32 Num, int32 Den);   // BundleItem.java:159-163 min(1 + Mth.mulAndTruncate(weight, 12), 13); Mth.java:780-782 Num * 12 / Den, int division truncates
int32 MCItemBundleBarColor(int32 Num, int32 Den);   // BundleItem.java:165-169 weight >= ONE ? FULL_BAR_COLOR (:36) : BAR_COLOR (:37)

// Q423: the bundle weight fraction shared by the hotbar, creative, merchant and tooltip draw calls; moved here from the
// MCScreenWidget.cpp statics (:296-322). BundleContents.getWeight (m264 BundleContents.java:73-81) + computeContentWeight (:54-71).
// Start Num = 0, Den = 1; entries are added with MCItemBundleAddFraction.
void MCItemBundleAddFraction(int64& AN, int64& AD, int64 BN, int64 BD);
void MCItemBundleEntryWeight(const FMCHudState::FMCBundleSlotEntry& E, int64& Num, int64& Den);

// ItemCooldowns.getCooldownGroup (ItemCooldowns.java:47-51): the USE_COOLDOWN component's cooldownGroup (UseCooldown.java:17) if present, else the item's registry name.
inline FString MCItemCooldownGroup(const FString& RegistryName, const FString& ComponentGroup) { return ComponentGroup.IsEmpty() ? RegistryName : ComponentGroup; }
// Q423: the USE_COOLDOWN component's group from a slot's raw DataComponentPatch bytes (FSlot.Ext.Patch); wire format
// UseCooldown.java:23-25 (FLOAT ticks + optional(STRING) group). Empty when the component or the group is absent, so the
// caller falls back to the registry name through MCItemCooldownGroup (same capture as MCActions.cpp:400-404).
FString MCItemCooldownPatchGroup(const TArray<uint8>& Patch);

struct FMCItemCooldowns
{
	struct FInstance { FString Group; int32 StartTime = 0; int32 EndTime = 0; }; // ItemCooldowns.CooldownInstance record (:71)
	TArray<FInstance> Cooldowns; // ItemCooldowns.java:11 Map<Identifier, CooldownInstance>; put keeps the key's position on replace (:56-59)
	int32 TickCount = 0;         // ItemCooldowns.java:12

	void Read(FMCReader& R);                                   // ClientboundCooldownPacket STREAM_CODEC (:11-13): Identifier STRING_UTF8 (Identifier.java:20) + VAR_INT duration; handler ClientPacketListener.java:2001-2007
	void Tick();                                              // ItemCooldowns.java:29-42: tickCount++; drop entries with endTime <= tickCount
	float Percent(const FString& Group, float Partial) const; // ItemCooldowns.java:18-27: clamp((endTime - (tickCount + a)) / (endTime - startTime), 0, 1)
	void Reset() { Cooldowns.Empty(); TickCount = 0; }        // no vanilla equivalent; clears state
	void AddCooldown(const FString& Group, int32 Time);       // ItemCooldowns.java:56-59: put
	void RemoveCooldown(const FString& Group);                // ItemCooldowns.java:61-64: remove(group)
	FInstance* Find(const FString& Group) { for (FMCItemCooldowns::FInstance& I : Cooldowns) if (I.Group == Group) return &I; return nullptr; }
	const FInstance* Find(const FString& Group) const { return const_cast<FMCItemCooldowns*>(this)->Find(Group); }
};

// Hud.extractSlot pop animation (Hud.java:1088-1095): pop = getPopTime() - partialTick; if pop > 0: squeeze = 1 + pop / 5;
// pose translate(x + 8, y + 12), scale(1 / squeeze, (squeeze + 1) / 2), translate back.
struct FMCItemPop
{
	int32 PopTime = 0; // ItemStack.getPopTime (:1067), int ticks
	bool bActive = false;
	float Squeeze = 1.0f;          // Hud.java:1090
	float ScaleX = 1.0f, ScaleY = 1.0f; // Hud.java:1092 scale(1 / squeeze, (squeeze + 1) / 2)
	double PivotX = 0, PivotY = 0; // Hud.java:1091 pivot (x + 8, y + 12)

	void Update(int32 X, int32 Y, float PartialTick)
	{
		const float Pop = (float)PopTime - PartialTick; // Hud.java:1088 int - float -> float
		bActive = Pop > 0.0f;                           // Hud.java:1089
		if (bActive)
		{
			Squeeze = 1.0f + Pop / 5.0f;                 // Hud.java:1090
			ScaleX = 1.0f / Squeeze;                     // Hud.java:1092
			ScaleY = (Squeeze + 1.0f) / 2.0f;            // Hud.java:1092
			PivotX = X + 8;                              // Hud.java:1091 translate(x + 8, y + 12)
			PivotY = Y + 12;
		}
		else { Squeeze = 1.0f; ScaleX = 1.0f; ScaleY = 1.0f; }
	}

	// Sets the list pose so final = (OX, OY) + Scale * (x, y) matches translate(P) scale(sx, sy) translate(-P): O = P - s * P.
	// FMCGuiList carries one Scale, so ScaleX is stored there; OY folds in ScaleY.
	void Apply(FMCGuiList& L) const
	{
		if (!bActive) return;
		L.Pivot(PivotX, PivotY, ScaleX, ScaleY);
	}
	void Restore(FMCGuiList& L) const { L.Restore(); } // Hud.java:1100 popMatrix
};

// Q423: the shared 20 Hz partial tick for the screen cooldown overlays; moved here from the MCScreenWidget.cpp anonymous
// namespace (:155-156) so MCCreativeScreen.cpp / MCMerchantScreen.cpp (earlier in the unity TU) can read it too.
// Updated in UMCScreenWidget::NativeTick (MCScreenWidget.cpp:329-331), consumed at Hud.java:1088 / ItemCooldowns.java:23.
extern float GScrTickAcc;
extern float GScrPartial;

// GuiGraphicsExtractor.itemDecorations (:920-928) in vanilla's order: itemBar, itemCooldown, itemCount.
// CountText overrides the count string (the @Nullable overrideItemCount parameter, :920); empty = null. Count <= 0 = empty stack (:921).
// Q423: BundleNum/BundleDen = the bundle contents weight Fraction (BundleItem.java:153-169); BundleDen <= 0 = not a bundle,
// then the bar takes the damage path (Item.java:233-245).
void MCItemDecor_Draw(FMCGuiList& L, int32 X, int32 Y, int32 Count, int32 Damage, int32 MaxDamage, float CooldownPercent, const FString& CountText = FString(), int32 BundleNum = 0, int32 BundleDen = 0);