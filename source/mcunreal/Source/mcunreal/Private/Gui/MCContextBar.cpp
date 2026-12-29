#include "Gui/MCContextBar.h"
#include "Gui/MCRichText.h"
#include "Gui/MCTooltip.h"
#include "Net/MCBuffer.h"

namespace
{
constexpr int32 BarW = 182, BarH = 5; enum EType { Nothing, Place, Chunk, Direction };
FVector2D OfChunk(const FMCWaypoint& W) { return FVector2D(W.ChunkX * 16 + 8.5, W.ChunkZ * 16 + 8.5); }
FVector Middle(const FMCWaypoint& W, const FMCContextInput& In) // of the block; the eyes of whoever stands there and is seen
{
	if (W.bIsUuid) if (const FMCContextEntity* E = In.Entities.FindByPredicate([&W](const FMCContextEntity& O) { return O.Id == W.Id; }); E && FMath::Abs(E->BlockX - W.X) + FMath::Abs(E->BlockY - W.Y) + FMath::Abs(E->BlockZ - W.Z) <= 3) return FVector(E->EyeX, E->EyeY, E->EyeZ); return FVector(W.X + 0.5, W.Y + 0.5, W.Z + 0.5);
}
double Far(const FMCWaypoint& W, const FMCContextInput& In) { const FVector C(In.CamX, In.CamY, In.CamZ); if (W.Type == Place) return FVector::Dist(C, FVector(W.X + 0.5, W.Y + 0.5, W.Z + 0.5)); if (W.Type != Chunk) return MAX_dbl; const FVector2D P = OfChunk(W); return FVector::Dist(C, FVector(P.X, FMath::FloorToDouble(In.CamY) + 0.5, P.Y)); }
float Aside(const FMCWaypoint& W, const FMCContextInput& In) // degrees to the right of where one looks
{
	double A = W.Azimuth; if (W.Type != Direction) { FVector2D P = OfChunk(W); if (W.Type == Place) { const FVector M = Middle(W, In); P = FVector2D(M.X, M.Z); } A = FMath::Atan2(In.ViewX - P.X, P.Y - In.ViewZ); } return FMath::FindDeltaAngleDegrees(In.CamYaw, (float)FMath::RadiansToDegrees(A));
}
int32 Above(const FMCWaypoint& W, const FMCContextInput& In) // 1: higher than the picture reaches, -1: lower
{
	const double Edge = FMath::Tan(FMath::DegreesToRadians(In.Fov / 2.0)), Tilt = FMath::DegreesToRadians((double)In.CamPitch); if (W.Type != Place) { const double Horizon = FMath::Abs(In.CamPitch) >= 90 ? In.CamPitch : FMath::Tan(Tilt) / Edge; return Horizon < -1 ? -1 : Horizon > 1 ? 1 : 0; }
	const FVector D = Middle(W, In) - FVector(In.ViewX, In.ViewY, In.ViewZ); const double Yaw = FMath::DegreesToRadians((double)In.CamYaw), Ahead = D.Z * FMath::Cos(Yaw) - D.X * FMath::Sin(Yaw), Deep = Ahead * FMath::Cos(Tilt) - D.Y * FMath::Sin(Tilt), Up = D.Y * FMath::Cos(Tilt) + Ahead * FMath::Sin(Tilt); if (FMath::Abs(Up) > FMath::Abs(Deep) * Edge) return Up > 0 ? 1 : -1; return Deep > 0 || Up == 0 ? 0 : Up > 0 ? -1 : 1; // behind one: the way the head has to go over
}
int32 InkOf(const FMCWaypoint& W) // the server's, else one of its own, always bright
{
	if (W.bHasColor) return W.Color; uint32 H = W.Id.A ^ W.Id.B ^ W.Id.C ^ W.Id.D; if (!W.bIsUuid) { H = 0; for (const TCHAR C : W.Name) H = H * 31 + C; } FLinearColor V = FLinearColor((H >> 16 & 255) / 255.0f, (H >> 8 & 255) / 255.0f, (H & 255) / 255.0f).LinearRGBToHSV(); V.B = 0.9f; const FLinearColor C = V.HSVToLinearRGB(); auto B = [](float F) { return FMath::RoundToInt32(F * 255); }; return (int32)(0xFF000000 | B(C.R) << 16 | B(C.G) << 8 | B(C.B));
}
const FString& Dot(const FMCWaypointStyle& S, double D) { static const FString None; const int32 N = S.Sprites.Num(); if (!N) return None; if (D < S.NearDistance || N == 1) return S.Sprites[0]; if (D >= S.FarDistance) return S.Sprites.Last(); return S.Sprites[FMath::Clamp(1 + (int32)((D - S.NearDistance) / (S.FarDistance - S.NearDistance) * (N - 2)), 0, N - 1)]; }
FMCWaypointStyle Style(const TCHAR* Key, int32 Near, int32 FarAway, std::initializer_list<const TCHAR*> Names) { FMCWaypointStyle S; S.Key = Key; S.NearDistance = Near; S.FarDistance = FarAway; for (const TCHAR* N : Names) S.Sprites.Add(FString(TEXT("hud/locator_bar_dot/")) + N); return S; }
}

void FMCWaypoints::Read(FMCReader& R)
{
	enum { Track, Untrack, Update }; const int32 What = (R.ReadVarInt() % 3 + 3) % 3; FMCWaypoint W; W.bIsUuid = R.ReadBool(); if (W.bIsUuid) W.Id = R.ReadUUID(); else W.Name = R.ReadUtf(); W.Style = R.ReadUtf(); W.bHasColor = R.ReadBool(); if (W.bHasColor) { W.Color = 0xFF; for (int32 I = 0; I < 3; ++I) W.Color = W.Color << 8 | R.ReadUByte(); }
	W.Type = FMath::Clamp(R.ReadVarInt(), 0, 3); if (W.Type == Place) { W.X = R.ReadVarInt(); W.Y = R.ReadVarInt(); W.Z = R.ReadVarInt(); } else if (W.Type == Chunk) { W.ChunkX = R.ReadVarInt(); W.ChunkZ = R.ReadVarInt(); } else if (W.Type == Direction) W.Azimuth = R.ReadFloat();
	const int32 I = Waypoints.IndexOfByPredicate([&W](const FMCWaypoint& O) { return O.bIsUuid == W.bIsUuid && (W.bIsUuid ? O.Id == W.Id : O.Name == W.Name); }); if (What == Untrack) { if (I >= 0) Waypoints.RemoveAt(I); return; } if (I < 0) { if (What == Track) Waypoints.Add(MoveTemp(W)); return; } FMCWaypoint& O = Waypoints[I]; if (What == Update) { if (O.Type != W.Type) return; W.Style = O.Style; W.bHasColor = O.bHasColor; W.Color = O.Color; } O = MoveTemp(W); // an update only moves it
}
const FMCWaypointStyle& FMCWaypoints::GetStyle(const FString& Key) const
{
	for (const FMCWaypointStyle& S : Styles) if (S.Key == Key) return S; static const FMCWaypointStyle Usual[] = { Style(TEXT("minecraft:default"), 128, 332, { TEXT("default_0"), TEXT("default_1"), TEXT("default_2"), TEXT("default_3") }), Style(TEXT("minecraft:bowtie"), 64, 332, { TEXT("bowtie"), TEXT("default_0"), TEXT("default_1"), TEXT("default_2"), TEXT("default_3") }), Style(TEXT(""), 0, 1, { TEXT("missingno") }) };
	return Key == Usual[0].Key ? Usual[0] : Key == Usual[1].Key ? Usual[1] : Usual[2];
}

void MCContextBar_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCContextInput& In, const FMCWaypoints& W)
{
	enum { None, Experience, Others, Leap }; constexpr int32 XpStays = 100; const bool bLoading = In.bRidingJumpable && (In.JumpRidingScale > 0 || In.JumpCooldown > 0), bWon = In.bHasExperience && (int64)In.XpDisplayStartTick + XpStays > In.TickCount; const int32 Shows = W.HasWaypoints() ? (bLoading ? Leap : bWon ? Experience : Others) : In.bRidingJumpable ? Leap : In.bHasExperience ? Experience : None; // the others give way to what is just happening
	const int32 X = (GuiW - BarW) / 2, Y = GuiH - 29; auto Bar = [&](const TCHAR* Name, int32 Wide) { if (Wide == BarW) L.Sprite(FString(TEXT("hud/")) + Name, X, Y, BarW, BarH); else if (Wide > 0) L.SpriteRegion(FString(TEXT("hud/")) + Name, BarW, BarH, 0, 0, X, Y, Wide, BarH); };
	if (Shows == Experience) { Bar(TEXT("experience_bar_background"), BarW); if (const int32 P = FMath::Min((int32)(In.XpProgress * (BarW + 1)), BarW)) Bar(TEXT("experience_bar_progress"), P); } else if (Shows == Others) Bar(TEXT("locator_bar_background"), BarW); else if (Shows == Leap) { Bar(TEXT("jump_bar_background"), BarW); if (In.JumpCooldown > 0) Bar(TEXT("jump_bar_cooldown"), BarW); else if (In.JumpRidingScale > 0) Bar(TEXT("jump_bar_progress"), FMath::FloorToInt32(In.JumpRidingScale * (BarW - 1)) + 1); }
	if (In.bHasExperience && In.XpLevel > 0) { const FMCRichText N = MCPlainText(MCLang(TEXT("gui.experience.level")).Replace(TEXT("%s"), *FString::FromInt(In.XpLevel))); constexpr int32 Black = 0xFF000000, Green = 0xFF80FF20; const int32 Nx = (GuiW - L.WidthOf(N)) / 2, Ny = GuiH - 35; for (const FIntPoint& D : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) }) L.String(N, Nx + D.X, Ny + D.Y, Black, false); L.String(N, Nx, Ny, Green, false); } // with a rim
	if (Shows != Others || !In.bHasCameraEntity) return; struct FSeen { const FMCWaypoint* W; double Far; }; TArray<FSeen> All; for (const FMCWaypoint& P : W.Waypoints) if (P.Type != Nothing && !(P.bIsUuid && P.Id == In.CameraUuid)) All.Add({ &P, Far(P, In) }); All.StableSort([](const FSeen& A, const FSeen& B) { return A.Far > B.Far; }); // the nearest one on top
	for (const FSeen& S : All)
	{
		constexpr float Side = 60; const float A = Aside(*S.W, In); if (A <= -Side || A > Side) continue; const int32 Dx = FMath::CeilToInt32((GuiW - 9) / 2.0f) + FMath::FloorToInt32(A * 173 / 2 / Side); L.Sprite(Dot(W.GetStyle(S.W->Style), S.Far), Dx, Y - 2, 9, 9, InkOf(*S.W));
		if (const int32 Up = Above(*S.W, In)) L.Sprite(Up > 0 ? TEXT("hud/locator_bar_arrow_up") : TEXT("hud/locator_bar_arrow_down"), Dx + 1, Y - 6 * Up, 7, 5);
	}
}
