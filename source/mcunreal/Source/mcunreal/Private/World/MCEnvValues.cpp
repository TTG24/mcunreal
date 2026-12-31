#include "World/MCEnvValues.h"
#include "Algo/BinarySearch.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

FVector4f MCEnv_Rgb(uint32 C) { return FVector4f(C >> 16 & 255, C >> 8 & 255, C & 255, 255) / 255.0f; }
FVector4f MCEnv_Value(const TSharedPtr<FJsonValue>& V)
{
	if (!V) return FVector4f(0, 0, 0, 0); if (V->Type == EJson::Boolean) return FVector4f(V->AsBool() ? 1 : 0, 0, 0, 0); if (V->Type == EJson::Number) return FVector4f((float)V->AsNumber(), 0, 0, 0); FString S; if (!V->TryGetString(S)) return FVector4f(0, 0, 0, 0);
	if (S.StartsWith(TEXT("#"))) { const uint32 C = (uint32)FCString::Strtoui64(*S + 1, nullptr, 16); FVector4f R = MCEnv_Rgb(C); if (S.Len() == 9) R.W = (C >> 24) / 255.0f; return R; }
	static const TArray<FString> Moon = { TEXT("full_moon"), TEXT("waning_gibbous"), TEXT("third_quarter"), TEXT("waning_crescent"), TEXT("new_moon"), TEXT("waxing_crescent"), TEXT("first_quarter"), TEXT("waxing_gibbous") }; return FVector4f((float)FMath::Max(Moon.Find(S), 0), 0, 0, 0);
}
float MCEnv_Number(const TSharedPtr<FJsonValue>& V) { return MCEnv_Value(V).X; }

// ---- the values and what is special about them ----

namespace
{
struct FAttrs
{
	TArray<TUniquePtr<FMCAttr>> All; TMap<FString, int32> ByKey;
	int32 Find(const FString& Name)
	{
		const FString Key = Name.Contains(TEXT(":")) ? Name : TEXT("minecraft:visual/") + Name; if (const int32* I = ByKey.Find(Key)) return *I; TUniquePtr<FMCAttr> A = MakeUnique<FMCAttr>(); A->Key = A->Short = Key; A->Short.RemoveFromStart(TEXT("minecraft:visual/")); const FString& S = A->Short;
		const auto Is = [&S](std::initializer_list<const TCHAR*> L) { for (const TCHAR* N : L) if (S == N) return true; return false; };
		A->bColor = Key.EndsWith(TEXT("_color")) || Key.EndsWith(TEXT("_tint")); A->bAngle = Key.EndsWith(TEXT("_angle")); A->bStep = Is({ TEXT("moon_phase"), TEXT("has_sky_occluder"), TEXT("default_dripstone_particle"), TEXT("minecraft:audio/background_music"), TEXT("minecraft:audio/ambient_sounds"), TEXT("minecraft:audio/firefly_bush_sounds"), TEXT("minecraft:gameplay/creaking_active"), TEXT("minecraft:gameplay/water_evaporates"), TEXT("minecraft:gameplay/piglins_zombify"), TEXT("minecraft:gameplay/fast_lava") });
		A->bByPlace = S == TEXT("minecraft:gameplay/sky_light_level") || (!A->bStep && !Key.Contains(TEXT(":audio/")) && !Key.Contains(TEXT("gameplay/")));

		static const TPair<const TCHAR*, float> Numbers[] = { { TEXT("fog_end_distance"), 1024 }, { TEXT("sky_fog_end_distance"), 512 }, { TEXT("cloud_fog_end_distance"), 2048 }, { TEXT("water_fog_start_distance"), -8 }, { TEXT("water_fog_end_distance"), 96 }, { TEXT("cloud_height"), 192.33f }, { TEXT("sky_light_factor"), 1 }, { TEXT("minecraft:gameplay/sky_light_level"), 15 }, { TEXT("minecraft:gameplay/piglins_zombify"), 1 }, { TEXT("minecraft:audio/music_volume"), 1 } };
		static const TPair<const TCHAR*, uint32> Colors[] = { { TEXT("fog_color"), 0 }, { TEXT("sky_color"), 0 }, { TEXT("ambient_light_color"), 0 }, { TEXT("water_fog_color"), 0x050533 }, { TEXT("block_light_tint"), 0xFFD88C }, { TEXT("sky_light_color"), 0xFFFFFF }, { TEXT("night_vision_color"), 0x999999 } };
		for (const auto& N : Numbers) if (S == N.Key) A->Usual.X = N.Value; for (const auto& C : Colors) if (S == C.Key) A->Usual = MCEnv_Rgb(C.Value);

		const auto Storm = [&](FMCAttr::EStorm How, FVector4f Rain, FVector4f Thunder) { A->Storm = How; A->Rain = Rain; A->Thunder = Thunder; }; const auto To = [&](FVector4f V, float Rain, float Thunder) { Storm(FMCAttr::Toward, FVector4f(V.X, V.Y, V.Z, Rain), FVector4f(V.X, V.Y, V.Z, Thunder)); }; constexpr float SomeRain = 0.3125f, SomeThunder = 0.52734375f;
		if (Is({ TEXT("sky_color") })) Storm(FMCAttr::Greyer, FVector4f(0.6f, 0.75f, 0, 0), FVector4f(0.24f, 0.94f, 0, 0)); else if (Is({ TEXT("cloud_color") })) Storm(FMCAttr::Greyer, FVector4f(0.24f, 0.5f, 0, 0), FVector4f(0.095f, 0.94f, 0, 0)); else if (Is({ TEXT("fog_color"), TEXT("sunrise_sunset_color") })) Storm(FMCAttr::Darker, MCEnv_Rgb(0x7F7F99), MCEnv_Rgb(0x3F3F4C));
		else if (Is({ TEXT("sky_light_color") })) To(MCEnv_Rgb(0x7A7AFF), SomeRain, SomeThunder); else if (Is({ TEXT("sky_light_factor") })) To(FVector4f(0.24f, 0, 0, 0), SomeRain, SomeThunder); else if (Is({ TEXT("minecraft:gameplay/sky_light_level") })) To(FVector4f(4, 0, 0, 0), SomeRain, SomeThunder); else if (Is({ TEXT("star_brightness") })) To(FVector4f(0, 0, 0, 0), 1, 1);
		return ByKey.Add(Key, All.Add(MoveTemp(A)));
	}
};
FAttrs& Attrs() { static FAttrs A; return A; }
FVector4f GreyOf(const FVector4f& V, float Bright, float Share) { const float G = FMath::Clamp((V.X * 0.3f + V.Y * 0.59f + V.Z * 0.11f) * Bright, 0.0f, 1.0f); FVector4f R = FMath::Lerp(V, FVector4f(G, G, G, 0), Share); R.W = V.W; return R; }
FVector4f KeepW(FVector4f V, float W) { V.W = W; return V; }
}
int32 FMCAttr::Id(const FString& Name) { return Attrs().Find(Name); }
int32 FMCAttr::Id(const TCHAR* Literal) { static TMap<const void*, int32> Seen; if (const int32* I = Seen.Find(Literal)) return *I; const int32 I = Attrs().Find(FString(Literal)); Seen.Add(Literal, I); return I; }
const FMCAttr& FMCAttr::Of(int32 I) { return *Attrs().All[I]; }

// ---- how one layer changes the one below ----

FVector4f FMCAttrChange::On(const FVector4f& V) const
{
	const auto One = [](float X) { return FVector4f(X, 0, 0, 0); }; const auto Each = [&](auto F) { return FVector4f(F(V.X, By.X), F(V.Y, By.Y), F(V.Z, By.Z), V.W); };
	switch (How)
	{
	case Replace: return By; case Times: return V * By; case Most: return FVector4f(FMath::Max(V.X, By.X), FMath::Max(V.Y, By.Y), FMath::Max(V.Z, By.Z), FMath::Max(V.W, By.W)); case Least: return One(FMath::Min(V.X, By.X)); case Plus: return One(V.X + By.X); case Minus: return One(V.X - By.X); case Blend: return One(FMath::Lerp(V.X, By.X, By.Y));
	case PlusColor: return Each([](float A, float B) { return FMath::Min(A + B, 1.0f); }); case MinusColor: return Each([](float A, float B) { return FMath::Max(A - B, 0.0f); }); case Grey: return GreyOf(V, By.X, By.Y);
	case BlendColor: { const float Both = By.W + V.W * (1 - By.W); return By.W <= 0 ? V : KeepW(FMath::Lerp(V, By, By.W / Both), Both); }
	default: { const bool A = V.X != 0, B = By.X != 0; const int32 Kind = (How - And) / 2; return One((Kind == 0 ? A && B : Kind == 1 ? A || B : A != B) != ((How - And) % 2 != 0)); }
	}
}
uint8 FMCAttrChange::HowOf(const FString& Word, bool bColor)
{
	static const TPair<const TCHAR*, uint8> All[] = { { TEXT("multiply"), Times }, { TEXT("maximum"), Most }, { TEXT("minimum"), Least }, { TEXT("add"), Plus }, { TEXT("subtract"), Minus }, { TEXT("alpha_blend"), Blend }, { TEXT("blend_to_gray"), Grey }, { TEXT("and"), And }, { TEXT("nand"), Nand }, { TEXT("or"), Or }, { TEXT("nor"), Nor }, { TEXT("xor"), Xor }, { TEXT("xnor"), Xnor } };
	for (const auto& W : All) if (Word == W.Key) return bColor && W.Value >= Plus && W.Value <= Blend ? W.Value + PlusColor - Plus : W.Value; return Replace;
}
FVector4f FMCAttrChange::Read(const FMCAttr& A, uint8 How, const TSharedPtr<FJsonValue>& V)
{
	if (!V) return FVector4f(0, 0, 0, 0); const TSharedPtr<FJsonObject>* O = nullptr; const TArray<TSharedPtr<FJsonValue>>* L = nullptr;
	if (V->Type == EJson::Object && V->TryGetObject(O)) { const bool bGrey = How == Grey; double X = 0, Y = 1; (*O)->TryGetNumberField(bGrey ? TEXT("brightness") : TEXT("value"), X); (*O)->TryGetNumberField(bGrey ? TEXT("factor") : TEXT("alpha"), Y); return FVector4f((float)X, (float)Y, 0, 0); }
	if (A.bColor && How != Grey) { if (V->Type == EJson::Array && V->TryGetArray(L) && L->Num() >= 3) { FVector4f R(0, 0, 0, 1); for (int32 I = 0; I < FMath::Min(L->Num(), 4); ++I) R[I] = (float)(*L)[I]->AsNumber(); return R; } if (V->Type == EJson::Number) { const uint32 C = (uint32)(int64)V->AsNumber(); return KeepW(MCEnv_Rgb(C), C >> 24 ? (C >> 24) / 255.0f : 1); } }
	FVector4f R = MCEnv_Value(V); if (How == Blend) R.Y = 1; return R;
}
FMCAttrChange FMCAttrChange::Read(const FMCAttr& A, const TSharedPtr<FJsonValue>& V)
{
	const TSharedPtr<FJsonObject>* O = nullptr; FString Word; if (!V || V->Type != EJson::Object || !V->TryGetObject(O) || !(*O)->TryGetStringField(TEXT("modifier"), Word)) return { Replace, Read(A, Replace, V) }; const uint8 How = HowOf(Word, A.bColor); return { How, Read(A, How, (*O)->TryGetField(TEXT("argument"))) };
}

// ---- with time ----

namespace
{
const TCHAR* const Shapes[] = { TEXT("back"), TEXT("bounce"), TEXT("circ"), TEXT("cubic"), TEXT("elastic"), TEXT("expo"), TEXT("quad"), TEXT("quart"), TEXT("quint"), TEXT("sine") }; enum { Back, Bounce, Circle, Cubic, Elastic, Expo, Quad, Quart, Quint, Sine };
double Slow(int32 Shape, double X, bool bHalf) // from 0 to 1, slow at the start; Half: the shape is used for one half of the way, where it swings a little further
{
	switch (Shape)
	{
	case Quad: return X * X; case Cubic: return X * X * X; case Quart: return FMath::Square(X * X); case Quint: return FMath::Square(X * X) * X; case Sine: return 1 - FMath::Cos(X * UE_DOUBLE_HALF_PI); case Circle: return 1 - FMath::Sqrt(FMath::Max(0.0, 1 - X * X)); case Expo: return X <= 0 ? 0 : FMath::Pow(2.0, 10 * X - 10);
	case Back: { const double Far = bHalf ? 1.70158 * 1.525 : 1.70158; return X * X * ((Far + 1) * X - Far); } case Elastic: { const double Period = bHalf ? 0.45 : 0.3; return X <= 0 || X >= 1 ? X : -FMath::Pow(2.0, 10 * X - 10) * FMath::Sin((X - 1 - Period / 4) * UE_DOUBLE_TWO_PI / Period); }
	default: { static const double Hops[4][3] = { { 1, 0, 0 }, { 2, 1.5, 0.75 }, { 2.5, 2.25, 0.9375 }, { 2.75, 2.625, 0.984375 } }; const double Y = 1 - X; for (const auto& H : Hops) if (Y * 2.75 <= H[0]) return 1 - (FMath::Square(Y * 2.75 - H[1]) + H[2]); return 0; } // a ball that comes to rest, backwards: until when, the middle of the hop, how high it stays
	}
}
}
float FMCEase::At(float X) const
{
	if (Shape == 0) return X; if (Shape == 1) return 0; if (Shape > 2) { const int32 Of = (Shape - 3) % 10, Way = (Shape - 3) / 10; if (Way == 0) return (float)Slow(Of, X, false); if (Way == 2) return (float)(1 - Slow(Of, 1 - X, false)); return (float)(X < 0.5f ? Slow(Of, 2.0 * X, true) / 2 : 1 - Slow(Of, 2 - 2.0 * X, true) / 2); }
	const auto Curve = [](float P1, float P2, float T) { const float U = 1 - T; return 3 * U * U * T * P1 + 3 * U * T * T * P2 + T * T * T; }; float Low = 0, High = 1; for (int32 I = 0; I < 22; ++I) { const float Mid = (Low + High) / 2; (Curve(X1, X2, Mid) < X ? Low : High) = Mid; } return Curve(Y1, Y2, (Low + High) / 2); // where on the curve X is
}
void FMCEase::Read(const FJsonObject& O)
{
	const TSharedPtr<FJsonObject>* Own = nullptr; const TArray<TSharedPtr<FJsonValue>>* L = nullptr; FString S; if (O.TryGetObjectField(TEXT("ease"), Own)) { Shape = 2; if ((*Own)->TryGetArrayField(TEXT("cubic_bezier"), L) && L->Num() >= 4) { X1 = (float)(*L)[0]->AsNumber(); Y1 = (float)(*L)[1]->AsNumber(); X2 = (float)(*L)[2]->AsNumber(); Y2 = (float)(*L)[3]->AsNumber(); } return; }
	if (!O.TryGetStringField(TEXT("ease"), S)) return; S.RemoveFromStart(TEXT("minecraft:")); if (S == TEXT("constant")) { Shape = 1; return; } static const TPair<const TCHAR*, int32> Ways[] = { { TEXT("in_out_"), 13 }, { TEXT("in_"), 3 }, { TEXT("out_"), 23 } }; for (const auto& W : Ways) if (S.RemoveFromStart(W.Key)) { for (int32 I = 0; I < 10; ++I) if (S == Shapes[I]) Shape = (uint8)(W.Value + I); return; }
}
float FMCTimeKeys::Between(int32 Period, int64 Tick, int32& A, int32& B) const
{
	const int32 N = Ticks.Num(); A = B = 0; if (N < 2) return 0; if (Period > 0) Tick = (Tick % Period + Period) % Period; const int32 Next = Algo::UpperBound(Ticks, (int32)FMath::Min<int64>(Tick, MAX_int32)); A = Next - 1; B = Next; int64 From, To;
	if (Next == 0 || Next == N) { if (Period <= 0) { A = B = Next ? N - 1 : 0; return 0; } A = N - 1; B = 0; From = Ticks[A] - (Next ? 0 : Period); To = From + Period - Ticks[A] + Ticks[0]; if (Next) To = (int64)Ticks[0] + Period; } else { From = Ticks[A]; To = Ticks[B]; } // over the end of the round and into the next one
	return Tick >= To ? 1 : Tick <= From ? 0 : Ease.At((float)(Tick - From) / (float)(To - From));
}
