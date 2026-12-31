#include "Gui/MCItemDecor.h"
#include "Gui/MCItemProps.h"
#include "Gui/MCScreen.h"

float GScrTickAcc = 0, GScrPartial = 0;

int32 MCArgbColor(int32 A, int32 R, int32 G, int32 B) { return (int32)((uint32)(A & 255) << 24 | (R & 255) << 16 | (G & 255) << 8 | (B & 255)); }
int32 MCArgbColorFromFloat(float A, float R, float G, float B) { auto V = [](float F) { return FMath::FloorToInt32(F * 255); }; return MCArgbColor(V(A), V(R), V(G), V(B)); }
int32 MCItemBarColor(int32 Damage, int32 MaxDamage) { const FColor C = FLinearColor(FMath::Max(0.0f, 1 - (float)Damage / MaxDamage) * 120, 1, 1).HSVToLinearRGB().ToFColor(false); return MCArgbColor(0, C.R, C.G, C.B); } // from green to red
int32 MCItemBarWidth(int32 Damage, int32 MaxDamage) { return FMath::Clamp(FMath::RoundToInt32(13 - Damage * 13.0f / MaxDamage), 0, 13); }
int32 MCItemBundleBarWidth(int32 Num, int32 Den) { return FMath::Min(1 + Num * 12 / Den, 13); }
int32 MCItemBundleBarColor(int32 Num, int32 Den) { constexpr int32 Full = 0xFFFF5454, Room = 0xFF7087FF; return Num >= Den ? Full : Room; }
void MCItemBundleAddFraction(int64& AN, int64& AD, int64 BN, int64 BD) { AN = AN * BD + BN * AD; AD *= BD; if (const int64 G = FMath::Abs(FMath::GreatestCommonDivisor(AN, AD)); G > 1) { AN /= G; AD /= G; } }
void MCItemBundleEntryWeight(const FMCHudState::FMCBundleSlotEntry& E, int64& Num, int64& Den) // a stack fills a whole one; a bundle in a bundle weighs what is in it and a sixteenth
{
	if (!MCScr_IsBundleItem(E.ItemId)) { MCItemBundleAddFraction(Num, Den, E.Count, E.bBees ? 1 : FMath::Max(1, MCItem_MaxStack(E.ItemId))); return; } int64 N = 1, D = 16; for (const auto& In : E.Nested) MCItemBundleEntryWeight(In, N, D); MCItemBundleAddFraction(Num, Den, N * E.Count, D);
}

void FMCItemCooldowns::Read(FMCReader& R) { const FString Group = R.ReadUtf(); if (const int32 Ticks = R.ReadVarInt()) AddCooldown(Group, Ticks); else RemoveCooldown(Group); }
void FMCItemCooldowns::Tick() { ++TickCount; Cooldowns.RemoveAll([this](const FInstance& I) { return I.EndTime <= TickCount; }); }
float FMCItemCooldowns::Percent(const FString& Group, float Partial) const { const FInstance* I = Find(Group); return I ? FMath::Clamp((I->EndTime - TickCount - Partial) / (I->EndTime - I->StartTime), 0.0f, 1.0f) : 0; }
void FMCItemCooldowns::AddCooldown(const FString& Group, int32 Time) { FInstance* I = const_cast<FInstance*>(Find(Group)); if (!I) { I = &Cooldowns.AddDefaulted_GetRef(); I->Group = Group; } I->StartTime = TickCount; I->EndTime = TickCount + Time; }
void FMCItemCooldowns::RemoveCooldown(const FString& Group) { Cooldowns.RemoveAll([&Group](const FInstance& I) { return I.Group == Group; }); }

void MCItemDecor_Draw(FMCGuiList& L, int32 X, int32 Y, int32 Count, int32 Damage, int32 MaxDamage, float CooldownPercent, const FString& CountText, int32 BundleNum, int32 BundleDen) // wear, how full it is, how long it must rest, how many
{
	if (Count <= 0) return; constexpr int32 Black = 0xFF000000, Veil = 0x7FFFFFFF; auto Bar = [&](int32 W, int32 Ink) { L.Fill(X + 2, Y + 13, X + 15, Y + 15, Black); L.Fill(X + 2, Y + 13, X + 2 + W, Y + 14, MCArgbOpaque(Ink)); }; if (BundleDen > 0 && BundleNum > 0) Bar(MCItemBundleBarWidth(BundleNum, BundleDen), MCItemBundleBarColor(BundleNum, BundleDen)); else if (MCItemBarVisible(Damage, MaxDamage)) Bar(MCItemBarWidth(Damage, MaxDamage), MCItemBarColor(Damage, MaxDamage));
	if (CooldownPercent > 0) { const int32 Top = Y + FMath::FloorToInt32(16 * (1 - CooldownPercent)); L.Fill(X, Top, X + 16, Top + FMath::CeilToInt32(16 * CooldownPercent), Veil); } if (Count != 1 || !CountText.IsEmpty()) { const FMCRichText N = MCPlainText(CountText.IsEmpty() ? FString::FromInt(Count) : CountText); L.String(N, X + 17 - L.WidthOf(N), Y + 9, -1, true); }
}
