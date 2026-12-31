#include "Gui/MCScreenOverlays.h"
#include "Gui/MCHudState.h"
#include "MCUltra.h"
#include "Player/MCOptions.h"
#include "Render/MCLook.h"

namespace
{
int32 Ink(float A, float R = 1, float G = 1, float B = 1) { auto V = [](float F) { return (uint32)FMath::Clamp(FMath::FloorToInt32(F * 255), 0, 255); }; return (int32)(V(A) << 24 | V(R) << 16 | V(G) << 8 | V(B)); }
void Cover(FMCGuiList& L, int32 W, int32 H, const FString& Name, int32 Color) { L.Texture(TEXT("textures/") + Name + TEXT(".png"), 0, 0, 0, 0, W, H, W, H, Color); }
void Spyglass(FMCGuiList& L, int32 W, int32 H, float Scale) // a round window, black around it
{
	const int32 Size = FMath::FloorToInt32(FMath::Min(W, H) * Scale), X = (W - Size) / 2, Y = (H - Size) / 2, X1 = X + Size, Y1 = Y + Size; constexpr int32 Black = 0xFF000000; L.Texture(TEXT("textures/misc/spyglass_scope.png"), X, Y, 0, 0, Size, Size, Size, Size); L.Fill(0, Y1, W, H, Black); L.Fill(0, 0, W, Y, Black); L.Fill(0, Y, X, Y1, Black); L.Fill(X1, Y, W, Y1, Black);
}
}

int32 MCGetVehicleMaxHearts(bool bShows, float MaxHealth) { return bShows ? FMath::Min((int32)(MaxHealth + 0.5f) / 2, 30) : 0; }
int32 MCGetVisibleVehicleHeartRows(int32 Hearts) { return FMath::DivideAndRoundUp(Hearts, 10); }
void MCOverlays_CameraOverlays(FMCGuiList& L, int32 W, int32 H, const FMCOverlayInput& In)
{
	if (In.bVignetteOption) { const float Dim = FMath::Clamp(In.VignetteBrightness, 0.0f, 1.0f), Red = FMath::Clamp(In.BorderWarning, 0.0f, 1.0f), Rest = FMath::Lerp(Dim, 1.0f, Red); Cover(L, W, H, TEXT("misc/vignette"), Ink(1, Dim * (1 - Red), Rest, Rest)); } // darkens the rim; it is taken away from the picture, so what stays is red
	if (In.bFirstPerson && In.bScoping) Spyglass(L, W, H, In.ScopeScale); else if (In.bFirstPerson && !In.CameraOverlayPath.IsEmpty()) Cover(L, W, H, In.CameraOverlayPath, -1); if (In.TicksFrozen > 0 && !(MCUltra_On() && MCLook_On() && GMCOptions.Get(TEXT("ultraLens")) > 0)) Cover(L, W, H, TEXT("misc/powder_snow_outline"), Ink(In.PercentFrozen)); // ULTRA has frost of its own on the lens
	if (const float P = FMath::Lerp(In.OPortalEffectIntensity, In.PortalEffectIntensity, In.PartialTicks); P > 0) { constexpr int32 Frames = 32, Size = 16; L.Texture(TEXT("textures/block/nether_portal.png"), 0, 0, 0, GMCHudState.TickCount % Frames * Size, W, H, Size, Frames * Size, Ink(P < 1 ? FMath::Pow(P, 4) * 0.8f + 0.2f : 1)); FMCGuiOp& Op = L.Ops.Last(); Op.UW = Op.VH = Size; }
	else if (const float N = In.NauseaIntensity * (1 - In.ScreenEffectScale); N > 0) { const double Ox = L.OX, Oy = L.OY, S = L.Scale, Grows = 2 - N; L.Scale = S * Grows; L.OX = Ox + S * W / 2 * (1 - Grows); L.OY = Oy + S * H / 2 * (1 - Grows); Cover(L, W, H, TEXT("misc/nausea"), Ink(1, 0.2f * N, 0.4f * N, 0.2f * N)); L.OX = Ox; L.OY = Oy; L.Scale = S; } // instead of a swaying picture
}
void MCOverlays_VehicleHealth(FMCGuiList& L, int32 W, int32 H, const FMCOverlayInput& In) // above the hunger, from the right, ten in a row
{
	if (!In.bHasVehicle) return; const int32 Has = FMath::CeilToInt32(In.VehicleHealth); for (int32 I = 0, N = MCGetVehicleMaxHearts(In.bVehicleShowHealth, In.VehicleMaxHealth); I < N; ++I) { const int32 X = W / 2 + 82 - I % 10 * 8, Y = H - 39 - I / 10 * 10, Left = Has - 2 * I; L.Sprite(TEXT("hud/heart/vehicle_container"), X, Y, 9, 9); if (Left > 0) L.Sprite(Left > 1 ? TEXT("hud/heart/vehicle_full") : TEXT("hud/heart/vehicle_half"), X, Y, 9, 9); }
}
void MCOverlays_Sleep(FMCGuiList& L, int32 W, int32 H, const FMCOverlayInput& In) { constexpr float Asleep = 100, Wakes = 10; constexpr int32 Night = 0x101020; if (const float T = In.SleepTimer; T > 0) L.Fill(0, 0, W, H, (int32)(220 * FMath::Clamp(T <= Asleep ? T / Asleep : 1 - (T - Asleep) / Wakes, 0.0f, 1.0f)) << 24 | Night); }

void MCOverlays_DrawEyeQuads(FMCGuiList& L, int32 W, int32 H, const FMCOverlayInput& In, float HudFov) // what is right before the eyes: the block one is stuck in, water, fire
{
	if (W <= 0 || H <= 0 || In.bAvatarIsSleeping) return; const double High = 1 / FMath::Tan(FMath::DegreesToRadians(HudFov) / 2), Wide = High * H / W;
	auto Card = [&](const FString& Path, double Half, const FBox2D& Uv, int32 Color, const FVector2D& Off = FVector2D::ZeroVector, double Turn = 0) // half a block away
	{
		constexpr double Away = 0.5; const double A = FMath::DegreesToRadians(Turn); FVector2D P[4]; for (int32 I = 0; I < 4; ++I) { const double X = I == 0 || I == 3 ? -Half : Half, Y = I < 2 ? -Half : Half, Px = X * FMath::Cos(A) - Away * FMath::Sin(A) + Off.X, Deep = X * FMath::Sin(A) + Away * FMath::Cos(A); P[I] = FVector2D((Wide * Px / Deep + 1) / 2 * W, (1 - High * (Y + Off.Y) / Deep) / 2 * H); }
		L.Quad(Path, { FMCGuiCorner{ P[0], Uv.Max }, FMCGuiCorner{ P[1], { Uv.Min.X, Uv.Max.Y } }, FMCGuiCorner{ P[2], Uv.Min }, FMCGuiCorner{ P[3], { Uv.Max.X, Uv.Min.Y } } }, Color);
	};
	if (In.bHasBlockOverlay) Card(In.BlockOverlayPath, 1, In.BlockUv, Ink(1, 0.1f, 0.1f, 0.1f)); if (!In.bFirstPerson || In.bIsSpectator) return; if (In.bHasWaterOverlay) Card(TEXT("textures/misc/underwater.png"), 1, FBox2D(In.WaterShift, In.WaterShift + 4), In.WaterColor);
	if (In.bOnFire) for (const double Side : { 1.0, -1.0 }) { Card(TEXT("strip:block/fire_1"), 0.5, In.FireUv, Ink(0.9f), FVector2D(0.24 * Side, -0.3), -10 * Side); L.Ops.Last().U = In.FireFrame; }
}
