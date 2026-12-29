#include "World/MCWorldBorder.h"

void FMCWorldBorder::Go(double A, double B, int64 Long) { if (A == B || Long <= 0) { Stay(B); return; } From = A; To = B; Ticks = Left = Long; Wide = WideWas = A; }
void FMCWorldBorder::ReadLerpSize(FMCReader& R) { const double A = R.ReadDouble(), B = R.ReadDouble(); Go(A, B, R.ReadVarLong()); }
void FMCWorldBorder::ReadInitialize(FMCReader& R) { ReadCenter(R); ReadLerpSize(R); Most = R.ReadVarInt(); WarningBlocks = R.ReadVarInt(); WarningTime = R.ReadVarInt(); }
void FMCWorldBorder::Tick() { WideWas = Wide; if (Ticks <= 0) return; if (--Left <= 0) { Stay(To); return; } Wide = FMath::Lerp(To, From, (double)Left / Ticks); }
double FMCWorldBorder::DistanceTo(double X, double Z) const { return FMath::Min(FMath::Min(X - MinX(0), MaxX(0) - X), FMath::Min(Z - MinZ(0), MaxZ(0) - Z)); }
float FMCWorldBorder::VignetteBrightness(double X, double Z) const { const double Warn = FMath::Max((double)WarningBlocks, FMath::Min(LerpSpeed() * WarningTime, FMath::Abs(LerpTarget() - Wide))); return Warn > 0 ? (float)FMath::Max(1 - DistanceTo(X, Z) / Warn, 0.0) : 0; } // earlier when it comes closer
void FMCWorldBorder::Build(const FVector& Cam, float Partial, double Far, double High, double NowMs, TArray<FQuad>& Out, float& OutAlpha, int32& OutColor) const
{
	constexpr int32 Stands = 0x20A0FF, Grows = 0x40FF80, Shrinks = 0xFF3030; constexpr double In = 0.01; OutColor = Ticks <= 0 ? Stands : To > From ? Grows : Shrinks; Out.Reset(); const FBox2D All(FVector2D(MinX(Partial), MinZ(Partial)), FVector2D(MaxX(Partial), MaxZ(Partial))), Close = All.ExpandBy(-Far); const FVector2D Eye(Cam.X, Cam.Z);
	OutAlpha = All.ExpandBy(Far).IsInsideOrOn(Eye) && !Close.IsInside(Eye) ? (float)FMath::Clamp(FMath::Pow(1 - DistanceTo(Cam.X, Cam.Z) / Far, 4), 0.0, 1.0) : 0; if (OutAlpha <= 0) return;
	const FVector2D Lo = FVector2D::Max(All.Min + In, FVector2D(FMath::FloorToDouble(Eye.X - Far), FMath::FloorToDouble(Eye.Y - Far))), Hi = FVector2D::Min(All.Max - In, FVector2D(FMath::CeilToDouble(Eye.X + Far), FMath::CeilToDouble(Eye.Y + Far))); const double Runs = FMath::Fmod(NowMs, 3000.0) / 3000, V = -FMath::Frac(Cam.Y / 2) + Runs; // the picture covers two blocks and runs once in three seconds
	auto Wall = [&](const FVector2D& A, const FVector2D& B) { const double U = FMath::Frac(FMath::FloorToDouble(A.X == B.X ? FMath::Min(A.Y, B.Y) : FMath::Min(A.X, B.X)) / 2) + Runs, U1 = U + FVector2D::Distance(A, B) / 2; FQuad Q; Q.P[0] = FVector(A.X, Cam.Y - High, A.Y); Q.P[1] = FVector(B.X, Cam.Y - High, B.Y); Q.P[2] = FVector(B.X, Cam.Y + High, B.Y); Q.P[3] = FVector(A.X, Cam.Y + High, A.Y); Q.UV[0] = { U, V + High }; Q.UV[1] = { U1, V + High }; Q.UV[2] = { U1, V }; Q.UV[3] = { U, V }; Out.Add(Q); };
	if (All.Max.Y - Eye.Y < Far) Wall({ Lo.X, Hi.Y }, Hi); if (Eye.X - All.Min.X < Far) Wall(Lo, { Lo.X, Hi.Y }); if (Eye.Y - All.Min.Y < Far) Wall({ Hi.X, Lo.Y }, Lo); if (All.Max.X - Eye.X < Far) Wall(Hi, { Hi.X, Lo.Y });
}
