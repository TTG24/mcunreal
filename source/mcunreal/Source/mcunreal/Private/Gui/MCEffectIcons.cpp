#include "Gui/MCEffectIcons.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCTooltipBox.h"
#include "Net/MCProtocol.h"
#include "Net/MCMods.h"
#include "Misc/FileHelper.h"

static const FMCEffectInfo All[] = {
	{ TEXT("speed"), true, 0x33EBFF }, { TEXT("slowness"), false, 0x8BAFE0 }, { TEXT("haste"), true, 0xD9C043 }, { TEXT("mining_fatigue"), false, 0x4A4217 }, { TEXT("strength"), true, 0xFFC700 }, { TEXT("instant_health"), true, 0xF82423 },
	{ TEXT("instant_damage"), false, 0xA9656A }, { TEXT("jump_boost"), true, 0xFDFF84 }, { TEXT("nausea"), false, 0x551D4A }, { TEXT("regeneration"), true, 0xCD5CAB }, { TEXT("resistance"), true, 0x9146F0 }, { TEXT("fire_resistance"), true, 0xFF9900 },
	{ TEXT("water_breathing"), true, 0x98DAC0 }, { TEXT("invisibility"), true, 0xF6F6F6 }, { TEXT("blindness"), false, 0x1F1F23 }, { TEXT("night_vision"), true, 0xC2FF66 }, { TEXT("hunger"), false, 0x587653 }, { TEXT("weakness"), false, 0x484D48 },
	{ TEXT("poison"), false, 0x87A363 }, { TEXT("wither"), false, 0x736156 }, { TEXT("health_boost"), true, 0xF87D23 }, { TEXT("absorption"), true, 0x2552A5 }, { TEXT("saturation"), true, 0xF82423 }, { TEXT("glowing"), false, 0x94A061 },
	{ TEXT("levitation"), false, 0xCEFFFF }, { TEXT("luck"), true, 0x59C106 }, { TEXT("unluck"), false, 0xC0A44D }, { TEXT("slow_falling"), true, 0xF3CFB9 }, { TEXT("conduit_power"), true, 0x1DC2D1 }, { TEXT("dolphins_grace"), true, 0x88A3BE },
	{ TEXT("bad_omen"), false, 0x0B6138 }, { TEXT("hero_of_the_village"), true, 0x44FF44 }, { TEXT("darkness"), false, 0x292721 }, { TEXT("trial_omen"), false, 0x16A6A6 }, { TEXT("raid_omen"), false, 0xDE4058 }, { TEXT("wind_charged"), false, 0xBDC9FF },
	{ TEXT("weaving"), false, 0x78695A }, { TEXT("oozing"), false, 0x99FFA3 }, { TEXT("infested"), false, 0x8C9B8C }, { TEXT("breath_of_the_nautilus"), true, 0x00FFEE }, { TEXT("freezing"), false, 0x9EEEEE } };
struct FModEffect { FString Name; FMCEffectInfo Info; };
static const TMap<int32, FModEffect>& OfMods() // "number, name, good, colour", made with the other tables
{
	static const TMap<int32, FModEffect> Map = [] { TMap<int32, FModEffect> M; TArray<FString> Lines, P; if (const FString File = MCMods().Any() ? MCMods_Table(TEXT("mcmodeffects.txt")) : FString(); FPaths::FileExists(File)) FFileHelper::LoadFileToStringArray(Lines, *File); for (const FString& L : Lines) if (L.ParseIntoArray(P, TEXT("\t")) == 4) M.Add(FCString::Atoi(*P[0]), { P[1], { nullptr, P[2] == TEXT("1"), FCString::Atoi(*P[3]) } }); for (auto& E : M) E.Value.Info.Name = *E.Value.Name; return M; }(); return Map;
}
const FMCEffectInfo* MCEffect_Info(int32 Id) { if (Id >= 0 && Id < (int32)UE_ARRAY_COUNT(All)) return &All[Id]; const FModEffect* E = OfMods().Find(Id); return E ? &E->Info : nullptr; }
FString MCEffect_Picture(const FMCEffectInfo& I) { FString Mod, Name; return FString(I.Name).Split(TEXT(":"), &Mod, &Name) ? Mod + TEXT(":mob_effect/") + Name : FString(TEXT("mob_effect/")) + I.Name; }
FString MCEffect_Said(const FMCEffectInfo& I) { const FString N = I.Name; return MCLang(*(N.Contains(TEXT(":")) ? TEXT("effect.") + N.Replace(TEXT(":"), TEXT(".")).Replace(TEXT("/"), TEXT(".")) : TEXT("effect.minecraft.") + N)); }

namespace
{
bool Before(const FMCEffectView& A, const FMCEffectView& B) // what a beacon gives last, else what is over soonest first
{
	constexpr int32 Long = 32147; if (A.bAmbient != B.bAmbient) return !A.bAmbient; if (A.Duration <= Long || B.Duration <= Long) if (!A.bAmbient) { const bool Ea = A.Duration == -1, Eb = B.Duration == -1; if (Ea != Eb) return Eb; if (A.Duration != B.Duration) return A.Duration < B.Duration; } const FMCEffectInfo *Ia = MCEffect_Info(A.Id), *Ib = MCEffect_Info(B.Id); return (Ia ? Ia->Color : 0) < (Ib ? Ib->Color : 0);
}
FString Picture(int32 Id) { const FMCEffectInfo* I = MCEffect_Info(Id); return I ? MCEffect_Picture(*I) : FString(TEXT("missingno")); }
FString TimeOf(int32 Ticks) { if (Ticks == -1) return MCLang(TEXT("effect.duration.infinite")); const int32 S = FMath::FloorToInt32(Ticks / GMCPace.TickRate), M = S / 60; return M < 60 ? FString::Printf(TEXT("%02d:%02d"), M, S % 60) : FString::Printf(TEXT("%02d:%02d:%02d"), M / 60, M % 60, S % 60); }
FString Shortened(const FMCGuiList& L, FString S, int32 Room) { if (L.WidthOf(MCPlainText(S)) <= Room) return S; while (!S.IsEmpty() && L.WidthOf(MCPlainText(S + TEXT("..."))) > Room) S.LeftChopInline(1); return S + TEXT("..."); }
}

void MCEffects_Draw(FMCGuiList& L, TArray<FMCEffectView> Effects, int32 GuiW, bool bDemo) // good ones above, bad ones below, from the right
{
	constexpr int32 Size = 24, Step = 25; Effects.StableSort([](const FMCEffectView& A, const FMCEffectView& B) { return Before(B, A); }); int32 Count[2] = {};
	for (const FMCEffectView& E : Effects) if (E.bShowIcon)
	{
		const FMCEffectInfo* I = MCEffect_Info(E.Id); const bool bBad = !I || !I->bBeneficial; const int32 X = GuiW - Step * ++Count[bBad], Y = 1 + (bDemo ? 15 : 0) + (bBad ? 26 : 0); L.Sprite(E.bAmbient ? TEXT("hud/effect_background_ambient") : TEXT("hud/effect_background"), X, Y, Size, Size);
		float Seen = 1; constexpr int32 Ends = 200; if (!E.bAmbient && E.Duration != -1 && E.Duration <= Ends) Seen = FMath::Clamp(FMath::Clamp(E.Duration / 100.0f, 0.0f, 0.5f) + FMath::Cos(E.Duration * UE_PI / 5) * FMath::Clamp((10 - E.Duration / 20) / 40.0f, 0.0f, 0.25f), 0.0f, 1.0f); // flickers in its last ten seconds
		L.Sprite(Picture(E.Id), X + 3, Y + 3, 18, 18, (int32)(Seen * 255) << 24 | 0xFFFFFF);
	}
}
void MCEffects_DrawInventory(FMCGuiList& L, const TArray<FMCEffectView>& Effects, int32 X0, int32 Y0, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY)
{
	constexpr int32 Icon = 32, Rim = 7, Grey = 0xFF808080; const int32 N = Effects.Num(), Room = GuiW - X0; if (!N || Room < Icon) return; const int32 Most = Room >= 120 ? Room - Rim : Icon, Step = N > 5 ? 132 / (N - 1) : 33; TArray<FMCEffectView> Sorted = Effects; Sorted.StableSort(Before);
	for (int32 I = 0; I < N; ++I)
	{
		const FMCEffectView& E = Sorted[I]; const FMCEffectInfo* Info = MCEffect_Info(E.Id); const int32 Y = Y0 + I * Step; FString Name = Info ? MCEffect_Said(*Info) : FString(); if (E.Amplifier >= 1 && E.Amplifier <= 9) Name += TEXT(" ") + MCLang(*FString::Printf(TEXT("enchantment.level.%d"), E.Amplifier + 1)); const FString Time = TimeOf(E.Duration);
		const int32 Wide = FMath::Min(Most, Icon + Rim + FMath::Max(L.WidthOf(MCPlainText(Name)), L.WidthOf(MCPlainText(Time)))), Words = Wide - Icon - Rim; L.Sprite(E.bAmbient ? TEXT("container/inventory/effect_background_ambient") : TEXT("container/inventory/effect_background"), X0, Y, Wide, Icon); FString Shown; if (Words > 0) { Shown = Shortened(L, Name, Words); L.String(MCPlainText(Shown), X0 + Icon, Y + Rim, -1); L.String(MCPlainText(Time), X0 + Icon, Y + Rim + 9, Grey); }
		if (Shown != Name && MouseX >= X0 && MouseX <= X0 + Wide && MouseY >= Y && MouseY <= Y + Step) MCTooltip_Draw(L, GuiW, GuiH, MouseX, MouseY, { MCPlainText(Name), MCPlainText(Time) }); L.Sprite(Picture(E.Id), X0 + Rim, Y + Rim, 18, 18); // what does not fit is told by the mouse
	}
}
