// MCHudBars.cpp: the crosshair and what stands above and in the hotbar.
#include "Gui/MCEffectIcons.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCHudState.h"
#include "Gui/MCMenuPages.h"
#include "Gui/MCScreenOverlays.h"
#include "Gui/MCTooltip.h"
#include "Net/MCConnection.h"
#include "Player/MCAim.h"
#include "Player/MCHand.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Player/MCStackParts.h"
#include "Sound/MCSoundManager.h"
#include "World/MCItemModels.h"

static bool Has(const TCHAR* Effect) { return GMCLEffects.ContainsByPredicate([Effect](const FMCLangEffect& E) { const FMCEffectInfo* I = MCEffect_Info(E.EffectId); return I && FCString::Strcmp(I->Name, Effect) == 0; }); }
static constexpr int32 Icon = 9, Apart = 8;

void FMCHud::Crosshair(FMCGuiList& L, int32 W, int32 H) const
{
	if (GMCDebug3DCrosshair) return; L.Sprite(TEXT("hud/crosshair"), (W - 15) / 2, (H - 15) / 2, 15, 15); if (GMCOptions.Get(TEXT("attackIndicator")) != 1) return; const float Ready = GMCHand.AttackStrength(0), Pause = (float)(20 / GMCPlayer.AttrAttackSpeed); const int32 X = W / 2 - 8, Y = H / 2 + 9; // under it: how far the arm is ready to hit hard
	if (Ready < 1) { L.Sprite(TEXT("hud/crosshair_attack_indicator_background"), X, Y, 16, 4); if (const int32 N = (int32)(Ready * 17)) L.SpriteRegion(TEXT("hud/crosshair_attack_indicator_progress"), 16, 4, 0, 0, X, Y, N, 4); return; } if (!bLivingTarget || Pause <= 5 || !Chat.Conn) return;
	const FVector Eye = GMCPlayer.Pos + FVector(0, GMCPlayer.EyeHeight(), 0); const FMCAim A = MCAim_From(*Chat.Conn, Eye, MCAim_Way(GMCPlayer.YRot, GMCPlayer.XRot)); if (A.Eid >= 0 && MCStack_Reaches(MCHandItem(GMCHand.bUsing ? GMCHand.UseHand : 0), FVector::Dist(Eye, A.Point), Chat.Conn->JoinGameGameType == MC264::GT_CREATIVE)) L.Sprite(TEXT("hud/crosshair_attack_indicator_full"), X, Y, 16, 16);
}
void FMCHud::Hotbar(FMCGuiList& L, int32 W, int32 H, float Partial) const
{
	const int32 Mid = W / 2, Chosen = FMath::Clamp(GMCHudState.SelectedSlot, 0, 8), Y = H - 19; const bool bRight = MainArm == 0, bSecond = GMCHudState.Inventory[45].Count > 0; // the second hand is on the other side
	auto Put = [&](int32 X, int32 Slot, int32 Seed) { const FMCHudState::FSlot& S = GMCHudState.Inventory[Slot]; if (S.Count <= 0 || S.ItemId <= 0) return; FMCItemPop P; P.PopTime = Pop[Slot]; P.Update(X, Y, Partial); MCMenu_DrawStack(L, S, X, Y, FString(), Seed, GMCHand.bUsing && Slot == (GMCHand.UseHand ? 45 : 36 + Chosen), false, &P); };
	L.Sprite(TEXT("hud/hotbar"), Mid - 91, H - 22, 182, 22); L.Sprite(TEXT("hud/hotbar_selection"), Mid - 92 + Chosen * 20, H - 23, 24, 23); if (bSecond) L.Sprite(bRight ? TEXT("hud/hotbar_offhand_right") : TEXT("hud/hotbar_offhand_left"), bRight ? Mid + 91 : Mid - 120, H - 23, 29, 24); for (int32 I = 0; I < 9; ++I) Put(Mid - 88 + I * 20, 36 + I, 1 + I); if (bSecond) Put(bRight ? Mid + 101 : Mid - 117, 45, 10);
	const float Ready = GMCHand.AttackStrength(0); if (GMCOptions.Get(TEXT("attackIndicator")) != 2 || Ready >= 1) return; constexpr int32 Size = 18; const int32 X = bRight ? Mid - 113 : Mid + 97, N = (int32)(Ready * 19); L.Sprite(TEXT("hud/hotbar_attack_indicator_background"), X, H - 20, Size, Size); L.SpriteRegion(TEXT("hud/hotbar_attack_indicator_progress"), Size, Size, 0, Size - N, X, H - 20 + Size - N, Size, N);
}
void FMCHud::Hearts(FMCGuiList& L, int32 W, int32 H) const // two points each; the golden ones stand behind the own
{
	const FMCHudState& S = GMCHudState; const int32 Now = FMath::CeilToInt32(S.Health), Was = S.DisplayHealth, Gold = FMath::CeilToInt32(Absorption), X0 = W / 2 - 91, Y0 = H - 39; const float Max = FMath::Max(MaxHealth, (float)FMath::Max(Was, Now)); const int32 Own = FMath::CeilToInt32(Max / 2), All = Own + FMath::DivideAndRoundUp(Gold, 2), Rows = FMath::CeilToInt32((Max + Gold) / 20), RowH = FMath::Max(12 - Rows, 3); const bool bBlinks = MCHudIsBlinking();
	for (int32 I = 0; I < 10 && Armor > 0; ++I) L.Sprite(I * 2 + 1 < Armor ? TEXT("hud/armor_full") : I * 2 + 1 == Armor ? TEXT("hud/armor_half") : TEXT("hud/armor_empty"), X0 + I * Apart, Y0 - (Rows - 1) * RowH - 10, Icon, Icon);
	const TCHAR* const Hard = bHardcore ? TEXT("hardcore_") : TEXT(""); const TCHAR* const Kind = Has(TEXT("poison")) ? TEXT("poisoned_") : Has(TEXT("wither")) ? TEXT("withered_") : Frozen >= 140 ? TEXT("frozen_") : TEXT(""); const int32 Wave = Has(TEXT("regeneration")) ? S.TickCount % FMath::CeilToInt32(Max + 5) : -1; FRandomStream Shake(S.TickCount * 7919);
	auto Heart = [&](const TCHAR* Of, int32 X, int32 Y, bool bHalf, bool bOld) { L.Sprite(FString::Printf(TEXT("hud/heart/%s%s%s%s"), Of, Hard, bHalf ? TEXT("half") : TEXT("full"), bOld ? TEXT("_blinking") : TEXT("")), X, Y, Icon, Icon); };
	for (int32 I = All - 1; I >= 0; --I)
	{
		const int32 X = X0 + I % 10 * Apart, From = I * 2, Y = Y0 - I / 10 * RowH + (Now + Gold <= 4 ? Shake.RandHelper(2) : 0) - (I < Own && I == Wave ? 2 : 0); L.Sprite(FString::Printf(TEXT("hud/heart/container%s%s"), bHardcore ? TEXT("_hardcore") : TEXT(""), bBlinks ? TEXT("_blinking") : TEXT("")), X, Y, Icon, Icon);
		if (I >= Own) { if (const int32 G = From - Own * 2; G < Gold) Heart(FCString::Strcmp(Kind, TEXT("withered_")) ? TEXT("absorbing_") : Kind, X, Y, G + 1 == Gold, false); continue; } if (bBlinks && From < Was) Heart(Kind, X, Y, From + 1 == Was, true); if (From < Now) Heart(Kind, X, Y, From + 1 == Now, false);
	}
}
void FMCHud::Food(FMCGuiList& L, int32 W, int32 H) const
{
	const FMCHudState& S = GMCHudState; const TCHAR* const Kind = Has(TEXT("hunger")) ? TEXT("_hunger") : TEXT(""); FRandomStream Shake(S.TickCount * 104729); const bool bShakes = S.Saturation <= 0 && S.TickCount % (S.Food * 3 + 1) == 0;
	for (int32 I = 0; I < 10; ++I) { const int32 X = W / 2 + 91 - I * Apart - Icon, Y = H - 39 + (bShakes ? Shake.RandHelper(3) - 1 : 0); L.Sprite(FString(TEXT("hud/food_empty")) + Kind, X, Y, Icon, Icon); if (I * 2 < S.Food) L.Sprite(FString(I * 2 + 1 < S.Food ? TEXT("hud/food_full") : TEXT("hud/food_half")) + Kind, X, Y, Icon, Icon); }
}
void FMCHud::Bubbles(FMCGuiList& L, int32 W, int32 H, int32 VehicleHearts) const
{
	constexpr int32 Most = 300; const int32 Left = FMath::Clamp(Air, 0, Most); const bool bUnder = GMCPlayer.bEyeInWater; if (!bUnder) { LastBubble = 0; if (Left >= Most) return; } auto After = [Left](int32 Ticks) { return FMath::CeilToInt32((Left + Ticks) * 10 / (float)Most); }; // how many are left then
	const int32 Whole = After(-2), Soon = After(0), Gone = 10 - After(Left && bUnder ? 1 : 0), Y = H - 49 - (VehicleHearts ? 0 : 10) - (MCGetVisibleVehicleHeartRows(VehicleHearts) - 1) * 10;
	for (int32 I = 1; I <= 10; ++I)
	{
		const int32 X = W / 2 + 91 - (I - 1) * Apart - Icon; if (I <= Whole) { L.Sprite(TEXT("hud/air"), X, Y, Icon, Icon); continue; }
		if (bUnder && Whole != Soon && I == Soon) { L.Sprite(TEXT("hud/air_bursting"), X, Y, Icon, Icon); if (LastBubble != I) { LastBubble = I; MCSoundManager::PlayPlayer(TEXT("ui.hud.bubble_pop"), 0.5f + 0.1f * FMath::Max(0, Gone - 2), 1 + 0.1f * FMath::Max(0, Gone - 4)); } } else if (I > 10 - Gone) L.Sprite(TEXT("hud/air_empty"), X, Y + (Gone == 10 && GMCHudState.TickCount % 2 == 0 ? FMath::RandHelper(2) : 0), Icon, Icon);
	}
}
