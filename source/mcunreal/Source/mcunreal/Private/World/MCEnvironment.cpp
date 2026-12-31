#include "World/MCEnvironment.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Gui/MCHud.h"
#include "HAL/IConsoleManager.h"
#include "MCUnreal.h"
#include "Net/MCProtocol.h"
#include "Player/MCOptions.h"
#include "Util/MCDice.h"

bool MCEnvLayerIsDisabled(const FString& Id, int32 Layer); bool MCEnvAnyLayerDisabled(const FString& Id); // layers that the player has switched off on the page about them (Gui/MCEnvAttributeScreen.cpp)

namespace
{
FVector3f Xyz(const FVector4f& V) { return FVector3f(V.X, V.Y, V.Z); }
FVector3f Held(const FVector3f& V) { return FVector3f(FMath::Clamp(V.X, 0.0f, 1.0f), FMath::Clamp(V.Y, 0.0f, 1.0f), FMath::Clamp(V.Z, 0.0f, 1.0f)); }
const FVector3f BossTint(0.7f, 0.6f, 0.6f);
}

FMCEnvironment& FMCEnvironment::Get() { static FMCEnvironment E = [] { FMCEnvironment N; N.Load(); return N; }(); return E; }

// ---- time and weather ----

int64 FMCEnvironment::DayTicks() const { const FClock* C = Clocks.Find(Dim.Clock.IsEmpty() ? FString(TEXT("minecraft:overworld")) : Dim.Clock); return C ? C->Total : 6000; }

void FMCEnvironment::Tick()
{
	Again(); if (bTimedMotes) Here.Reset(); PrevRain = Rain; PrevThunder = Thunder; const auto Chance = [] { return FMath::FRand(); }; Flicker = (Flicker + (Chance() - Chance()) * Chance() * Chance() * 0.1f) * 0.9f; // torches are never quite still
	if (GMCPace.RunsNormally())
	{
		++GameTime; for (auto& P : Clocks) { FClock& C = P.Value; C.Prev = C.Total; const float Far = C.Partial + C.Rate, Whole = FMath::FloorToFloat(Far); C.Total += (int64)Whole; C.Partial = Far - Whole; }
		BossWas = Boss; Boss = GMCHud.Boss.DarkenScreen() ? FMath::Min(Boss + 0.05f, 1.0f) : FMath::Max(Boss - 0.0125f, 0.0f);
	}
	TickFlash();
}

void FMCEnvironment::TickPlayer(bool bWet, int32 Conduit)
{
	bEyeInWater = bWet; ConduitPower = Conduit; InWater = FMath::Clamp(InWater + (!bWet ? -10 : bSpectator ? 10 : 1), 0, 600); Darkness = FMath::Clamp(Darkness + (Effects.Darkness ? 1 : -1) / 22.0f, 0.0f, 1.0f);
	for (int32* Left : { &Effects.NightVision, &Effects.Blindness, &Effects.Darkness, &Effects.FireResistance }) *Left -= *Left > 0;
}

void FMCEnvironment::TickFlash() // the sky of the end lights up once in every half minute, at a time, for a while and at a place that the clock decides
{
	constexpr int32 Round = 600; const FClock* C = Dim.Skybox == TEXT("end") ? Clocks.Find(TEXT("minecraft:the_end")) : nullptr; Flash.Was = C ? Flash.Now : 0; Flash.Now = 0; if (!C) return;
	if (const int64 At = C->Total / Round; At != Flash.Round) { Flash.Round = At; FMCDice Dice(At); Dice.Unit(); Flash.From = Dice.Below(201); Flash.Long = 100 + Dice.Below(FMath::Min(380, Round - Flash.From) - 99); Flash.X = Dice.Unit() * 70 - 60; Flash.Y = Dice.Unit() * 360 - 180; }
	const float Way = Flash.Long > 0 ? (float)(C->Total % Round - Flash.From) / Flash.Long : -1; if (Way >= 0 && Way <= 1) Flash.Now = FMath::Sin(Way * UE_PI);
}

// ---- the biomes round a place ----

void FMCEnvironment::SampleBiomes(const FVector& Pos, TFunctionRef<const FString*(int32, int32, int32)> BiomeAt, FBiomeMix& Out) // in steps of four blocks, near ones count more: 1 4 6 4 1
{
	Out.Reset(); static const float Weight[7] = { 0, 1, 4, 6, 4, 1, 0 }; int32 From[3]; float Share[3][6]; for (int32 A = 0; A < 3; ++A) { const double P = Pos[A] / 4 - 0.5; const int32 Whole = FMath::FloorToInt32(P); From[A] = Whole - 2; for (int32 I = 0; I < 6; ++I) Share[A][I] = FMath::Lerp(Weight[I + 1], Weight[I], (float)(P - Whole)); }
	float All = 0; const FString* Last = nullptr; int32 At = -1;
	for (int32 X = 0; X < 6; ++X) for (int32 Z = 0; Z < 6; ++Z) for (int32 Y = 0; Y < 6; ++Y)
	{
		const float W = Share[0][X] * Share[1][Y] * Share[2][Z]; const FString* B = W > 0 ? BiomeAt((From[0] + X) * 4 + 2, (From[1] + Y) * 4 + 2, (From[2] + Z) * 4 + 2) : nullptr; if (!B) continue; All += W;
		if (B != Last) { Last = B; At = Out.IndexOfByPredicate([B](const auto& O) { return O.Key == *B; }); if (At < 0) At = Out.Emplace(*B, 0.0f); } Out[At].Value += W;
	}
	for (auto& B : Out) B.Value /= All;
}

// ---- values ----

TArray<FMCEnvironment::FTimed, TInlineAllocator<8>> FMCEnvironment::Timed() const { TArray<FTimed, TInlineAllocator<8>> L; for (const FString& Id : Dim.Timelines) if (const FTimeline* T = Now.Timelines.Find(Id)) L.Add({ T, Clocks.Find(T->Clock) }); return L; }

const FVector4f& FMCEnvironment::Eval(int32 Id) const
{
	if (StampPartial != PartialTick) { StampPartial = PartialTick; ++Stamp; } if (!Known.IsValidIndex(Id)) Known.SetNumZeroed(Id + 16); if (Known[Id].Key != Stamp) { const FVector4f V = Compute(Id, nullptr, nullptr); Known[Id] = { Stamp, V }; } return Known[Id].Value;
}

FVector4f FMCEnvironment::Compute(int32 Id, const FBiomeMix* At, TArray<FLayerValue>* Trace) const
{
	const FMCAttr& A = FMCAttr::Of(Id); FVector4f V = A.Usual; const bool bSomeOff = MCEnvAnyLayerDisabled(A.Key); int32 Layer = 0; const auto On = [&] { return !bSomeOff || !MCEnvLayerIsDisabled(A.Key, Layer++); };
	const auto Note = [&](int32 Kind, const FMCAttrChange* C, bool bOn) { if (Trace) Trace->Add({ Kind, C ? C->How : (uint8)255, !bOn, V, C ? C->By : FVector4f(0, 0, 0, 0) }); }; if (Trace) Trace->Add({ -1, 0, false, V });
	if (const FMCAttrChange* C = Dim.Layer.Find(Id)) { const bool bOn = On(); if (bOn) V = C->On(V); Note(0, C, bOn); }

	const auto OfBiome = [&](const FString& Name) { const FLayer* L = Now.BiomeLayers.Find(Name); return L ? L->Find(Id) : nullptr; }; const auto In = [&](const FString& Name) { const FMCAttrChange* C = OfBiome(Name); return C ? C->On(V) : V; };
	const auto Mixed = [&](const FBiomeMix& M) { if (M.Num() == 1) return In(M[0].Key); FVector4f Sum(0, 0, 0, 0); for (const auto& B : M) Sum += In(B.Key) * B.Value; return Sum; };
	bool bAnyBiome = false; if (bSomeOff || Trace) for (const auto& B : Now.BiomeLayers) bAnyBiome |= B.Value.Contains(Id); const bool bBiomes = !bAnyBiome || On(); // all biomes together are one layer
	if (bBiomes) { if (!A.bByPlace) V = In(At && At->Num() ? (*At)[0].Key : BiomeId); else if (At && At->Num()) V = Mixed(*At); else if (CamMix.Num()) V = FMath::Lerp(Mixed(PrevMix), Mixed(CamMix), PartialTick); else V = In(BiomeId); } if (bAnyBiome) Note(1, OfBiome(BiomeId), bBiomes);

	for (const FTimed& T : Timed())
	{
		const FMCTimeKeys* K = T.Line->Keys.Find(Id); if (!K || !K->Values.Num()) continue; const int64 Is = T.Clock ? T.Clock->Total : 6000, Was = T.Clock ? T.Clock->Prev : 6000; const FMCAttrChange C = K->Now(T.Line->Period, Is); FMCAttrChange Shown = C; const bool bOn = On();
		if (Is != Was && !A.bStep) { const FVector4f B = K->Now(T.Line->Period, Was).By; if (!A.bAngle) Shown.By = FMath::Lerp(B, C.By, PartialTick); else if (const float D = FMath::FindDeltaAngleDegrees(B.X, C.By.X); FMath::Abs(D) < 90) Shown.By.X = B.X + D * PartialTick; } // between two ticks; when the clock is set anew the sun does not run through the sky
		if (bOn) V = Shown.On(V); Note(2, &C, bOn);
	}

	if (A.Storm != FMCAttr::Dry && Dim.bSkyLight && !Dim.bCeiling && LevelName != TEXT("minecraft:the_end"))
	{
		const bool bOn = On(); const float Loud = ThunderLevel(), Wet = RainLevel() - Loud; const auto Fall = [&](float Share, const FVector4f& P)
		{
			if (Share <= 0) return; FVector4f To; if (A.Storm == FMCAttr::Greyer) To = FMCAttrChange{ FMCAttrChange::Grey, P }.On(V); else if (A.Storm == FMCAttr::Darker) To = V * P; else To = FMath::Lerp(V, P, P.W); To.W = V.W; V = FMath::Lerp(V, To, Share);
		};
		if (bOn) { Fall(Wet, A.Rain); Fall(Loud, A.Thunder); } Note(3, nullptr, bOn);
	}
	static const int32 SkyColor = FMCAttr::Id(FString(TEXT("sky_color"))), SkyLight = FMCAttr::Id(FString(TEXT("sky_light_factor"))); if (SkyFlashTime > 0 && (Id == SkyColor || Id == SkyLight) && On()) { if (Id == SkyLight) V.X = 1; else { const float W = V.W; V = FMath::Lerp(V, FVector4f(0.8f, 0.8f, 1, 0), 0.22f); V.W = W; } } // lightning
	return V;
}

FVector4f FMCEnvironment::AfterTimelines(const FString& Name, const FVector4f& In) const { const int32 Id = FMCAttr::Id(Name); FVector4f V = In; for (const FTimed& T : Timed()) if (const FMCTimeKeys* K = T.Line->Keys.Find(Id); K && K->Values.Num()) V = K->Now(T.Line->Period, T.Clock ? T.Clock->Total : 6000).On(V); return V; }
TSharedPtr<FJsonValue> FMCEnvironment::TimelineValue(const FString& Name) const // the last one that says something wins
{
	const int32 Id = FMCAttr::Id(Name); TSharedPtr<FJsonValue> V; for (const FTimed& T : Timed()) if (const FMCTimeKeys* K = T.Line->Keys.Find(Id); K && K->Things.Num()) { int32 A, B; V = K->Things[K->Between(T.Line->Period, T.Clock ? T.Clock->Total : 6000, A, B) >= 1 ? B : A]; } return V;
}

// ---- light ----

float FMCEnvironment::DarknessPulse() const { const float Much = (float)GMCOptions.Get(TEXT("darknessEffectScale")); return FMath::Max(FMath::Cos((GameTime % 80 - PartialTick) * UE_PI / 40) * 0.45f * Darkness * Much, 0.0f) * Much; }
float FMCEnvironment::GetWaterVision() const { return bEyeInWater ? 0.6f * FMath::Min(InWater / 100.0f, 1.0f) + 0.4f * FMath::Clamp((InWater - 100) / 500.0f, 0.0f, 1.0f) : 0; } // eyes get used to water: quickly in five seconds, the rest in half a minute
float FMCEnvironment::NightVisionScale(bool bForLightmap) const // the last ten seconds of the potion flicker; a conduit gives the same in water
{
	const int32 Left = Effects.NightVision; if (!Left) return bForLightmap && ConduitPower ? GetWaterVision() : 0; return Left < 0 || Left > 200 ? 1 : 0.7f + 0.3f * FMath::Sin((Left - PartialTick) * UE_PI / 5);
}

// A light level is no brightness: L / (4 - 3 L) of it. The sky gives its colour, lamps theirs, which gets whiter at both ends; then what the boss and the darkness take, and what the option Brightness gives back.
void FMCEnvironment::Lightmap(TFunctionRef<void(int32, int32, const FVector3f&)> Put, float NightVision, int32 OnlyBlock, int32 OnlySky) const
{
	const FVector3f Least = FVector3f::Max(Rgb(TEXT("ambient_light_color")), Rgb(TEXT("night_vision_color")) * NightVision), Lamp = Rgb(TEXT("block_light_tint")); float FromSky = Float(TEXT("sky_light_factor")); if (GMCOptions.Get(TEXT("hideLightningFlashes")) == 0) FromSky += FMath::Lerp(Flash.Was, Flash.Now, PartialTick) / (GMCHud.Boss.WorldFog() ? 3 : 1);
	const FVector3f Sun = Rgb(TEXT("sky_light_color")) * FromSky, White(1, 1, 1), Taken = FMath::Lerp(White, BossTint, BossShare()), Pulse(DarknessPulse()); const auto Seen = [](int32 Level) { const float L = Level / 15.0f; return L / (4 - 3 * L); };
	for (int32 Block = 0; Block < 16; ++Block)
	{
		if (OnlyBlock >= 0 && Block != OnlyBlock) continue; const FVector3f Near = Least + FMath::Lerp(Lamp, White, 0.9f * FMath::Square(Block / 7.5f - 1)) * (Seen(Block) * (1.4f + Flicker));
		for (int32 Sky = 0; Sky < 16; ++Sky) { if (OnlySky >= 0 && Sky != OnlySky) continue; FVector3f C = Held((Near + Sun * Seen(Sky)) * Taken - Pulse); if (const float Most = C.GetMax(); Most > 0) C *= FMath::Lerp(1.0f, (1 - FMath::Square(FMath::Square(1 - Most))) / Most, Brightness); Put(Block, Sky, C); }
	}
}
FVector3f FMCEnvironment::Lightmap(int32 Block, int32 Sky, float NightVision) const { FVector3f One(0, 0, 0); Lightmap([&One](int32, int32, const FVector3f& C) { One = C; }, NightVision, FMath::Clamp(Block, 0, 15), FMath::Clamp(Sky, 0, 15)); return One; }

// ---- fog ----

FVector3f FMCEnvironment::Air(const FVector3f& Look) const // the fog at the horizon: the colour of the place, towards the sun that of the evening, and the further one sees the more of the sky
{
	FVector3f Fog = Rgb(TEXT("fog_color")), Sky = Rgb(TEXT("sky_color")); if (RenderDistance >= 4) { const FVector4f Red = Argb(TEXT("sunrise_sunset_color")); const float To = FMath::Sin(FMath::DegreesToRadians(Float(TEXT("sun_angle")))) > 0 ? -Look.X : Look.X; if (To > 0 && Red.W > 0) Fog = FMath::Lerp(Fog, Xyz(Red), To * Red.W); }
	const float Wet = RainLevel(), Loud = ThunderLevel(), Far = FMath::Min(Float(TEXT("sky_fog_end_distance")) / 16, (float)RenderDistance); Sky *= FVector3f(1 - Wet * 0.5f, 1 - Wet * 0.5f, 1 - Wet * 0.4f) * (1 - Loud * 0.5f); return FMath::Lerp(Fog, Sky, 1 - FMath::Pow(FMath::Lerp(0.25f, 1.0f, FMath::Clamp(Far / 32, 0.0f, 1.0f)), 0.25f));
}

FMCEnvironment::FFog FMCEnvironment::ComputeFog(const FVector3f& Look, const FVector& Eye, int32 Medium, int32 EyeSkyLight, float DeltaTicks)
{
	enum { InAir, InTheWater, InLava, InSnow }; FFog F; const float Far = RenderDistance * 16.0f, Used = Medium == InTheWater ? GetWaterVision() : 0; F.RenderEnd = Far; F.RenderStart = Far - FMath::Clamp(Far / 10, 4.0f, 64.0f); const auto Set = [&F](float From, float To, float Sky) { F.EnvStart = From; F.EnvEnd = To; F.SkyEnd = F.CloudEnd = Sky; };
	if (Medium >= InLava) { if (bSpectator) Set(-8, Far / 2, Far / 2); else if (Medium == InSnow) Set(0, 2, 2); else if (Effects.FireResistance) Set(0, 5, 5); else Set(0.25f, 1, 1); }
	else if (const int32 Left = Effects.Blindness) { const float To = Left < 0 ? 5 : FMath::Lerp(Far, 5.0f, FMath::Min(Left / 20.0f, 1.0f)); Set(To / 4, To, To * 0.8f); } else if (Effects.Darkness) { const float To = FMath::Lerp(Far, 15.0f, Darkness); Set(To * 0.75f, To, To); }
	else if (Medium == InTheWater) { const float To = Float(TEXT("water_fog_end_distance")) * FMath::Max(Used, 0.25f); Set(Float(TEXT("water_fog_start_distance")), To, To); }
	else
	{
		const float Open = FMath::Clamp((EyeSkyLight - 8) / 7.0f, 0.0f, 1.0f), End = Float(TEXT("fog_end_distance")); RainFog += (RainLevel() * Open * (Biome(BiomeId).bPrecipitation ? 1 : 0.5f) - RainFog) * DeltaTicks * 0.2f; // rain closes in slowly, and not under a roof
		const float Wider = FMath::Max(RenderDistance / 32.0f, 1.0f); Set((Float(TEXT("fog_start_distance")) - 160 * RainFog) * Wider, FMath::Max(End - 256 * RainFog, FMath::Min(End, 96.0f)) * Wider, FMath::Min(Far, Float(TEXT("sky_fog_end_distance")))); // Wider: more than 32 chunks Java cannot show; the haze keeps its look at 32
		F.CloudEnd = FMath::Min((float)GMCOptions.Get(TEXT("cloudRange")) * 16, Float(TEXT("cloud_fog_end_distance"))); if (GMCHud.Boss.WorldFog()) { F.EnvStart = FMath::Min(F.EnvStart, 10.0f); F.EnvEnd = F.SkyEnd = F.CloudEnd = FMath::Min(F.EnvEnd, 96.0f); }
	}

	static const FVector3f Lava = Xyz(MCEnv_Rgb(0x991900)), Snow = Xyz(MCEnv_Rgb(0x9FBBCC)); FVector3f C = Medium == InLava ? Lava : Medium == InSnow ? Snow : Medium == InTheWater ? Rgb(TEXT("water_fog_color")) : Air(Look);
	const float Void = bFlatWorld ? 1 : 32; float Dark = FMath::Clamp((Void + Dim.MinY - (float)Eye.Y) / Void, 0.0f, 1.0f); if (const int32 Left = Effects.Blindness) Dark = Left > 0 && Left < 20 ? FMath::Max(Dark, Left / 20.0f) : 1; else if (Effects.Darkness) Dark = FMath::Max(Dark, Darkness); // below the world it gets black
	if (Medium < InLava) C *= FMath::Square(1 - Dark); C = FMath::Lerp(C, C * BossTint, BossShare()); const float Lift = Medium == InTheWater ? Used : Effects.Darkness ? 0 : NightVisionScale(false); if (C.GetMin() > 0) C = FMath::Lerp(C, C / C.GetMax(), Lift); F.Color = C; return F;
}

static FAutoConsoleCommand CmdEnvDump(TEXT("mc.env.dump"), TEXT("Log the current environment: time, weather, light, fog."), FConsoleCommandDelegate::CreateLambda([]
{
	FMCEnvironment& E = FMCEnvironment::Get(); const FVector3f S = E.Rgb(TEXT("sky_color")) * 255, C = E.ComputeFog(FVector3f(0, 0, 1), FVector(0, 100, 0), 0, 15, 0).Color * 255; FString Light; for (const FIntPoint P : { FIntPoint(0, 15), FIntPoint(0, 0), FIntPoint(15, 0), FIntPoint(7, 0) }) { const FVector3f L = E.Lightmap(P.X, P.Y) * 255; Light += FString::Printf(TEXT(" (%s%d,%s%d)=(%.1f,%.1f,%.1f)"), Light.IsEmpty() ? TEXT("b") : TEXT(""), P.X, Light.IsEmpty() ? TEXT("s") : TEXT(""), P.Y, L.X, L.Y, L.Z); }
	UE_LOG(LogMCUnreal, Log, TEXT("ENVDUMP dim=%s biome=%s day=%lld rain=%.3f thunder=%.3f sun=%.3f stars=%.3f skyfactor=%.4f sky=(%.1f,%.1f,%.1f) fog=(%.1f,%.1f,%.1f) light%s"), *E.DimensionType(), *E.BiomeName(), E.DayTicks(), E.RainLevel(), E.ThunderLevel(), E.Float(TEXT("sun_angle")), E.Float(TEXT("star_brightness")), E.Float(TEXT("sky_light_factor")), S.X, S.Y, S.Z, C.X, C.Y, C.Z, *Light);
}));
