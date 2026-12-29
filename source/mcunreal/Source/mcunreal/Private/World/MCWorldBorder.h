// The border of the world, as the server sets and moves it.
#pragma once
#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

struct FMCWorldBorder
{
	int32 WarningTime = 15, WarningBlocks = 5; // seconds, blocks
	void ReadInitialize(FMCReader& R); void ReadCenter(FMCReader& R) { Middle.X = R.ReadDouble(); Middle.Y = R.ReadDouble(); } void ReadLerpSize(FMCReader& R); void ReadSize(FMCReader& R) { Stay(R.ReadDouble()); } void ReadWarningDelay(FMCReader& R) { WarningTime = R.ReadVarInt(); } void ReadWarningDistance(FMCReader& R) { WarningBlocks = R.ReadVarInt(); }
	void Tick(); void Reset() { *this = FMCWorldBorder(); }
	double Width() const { return Wide; }
	double MinX(float Partial) const { return Edge(Middle.X, -1, Partial); } double MaxX(float Partial) const { return Edge(Middle.X, 1, Partial); } double MinZ(float Partial) const { return Edge(Middle.Y, -1, Partial); } double MaxZ(float Partial) const { return Edge(Middle.Y, 1, Partial); }
	double DistanceTo(double X, double Z) const;           // blocks, below zero outside
	double LerpSpeed() const { return Ticks > 0 ? FMath::Abs(To - From) / Ticks : 0; } double LerpTarget() const { return Ticks > 0 ? To : Wide; }
	float VignetteBrightness(double X, double Z) const;    // 0 to 1: how red the picture is
	struct FQuad { FVector P[4]; FVector2D UV[4]; };
	void Build(const FVector& Cam, float Partial, double Far, double High, double NowMs, TArray<FQuad>& Out, float& OutAlpha, int32& OutColor) const; // the four walls as far as they can be seen
private:
	FVector2D Middle = FVector2D::ZeroVector; double Wide = 59999968, WideWas = 59999968, From = 0, To = 0; int64 Ticks = 0, Left = 0; int32 Most = 29999984; // Ticks: how long it moves in all, 0: it stands
	void Stay(double Size) { Wide = WideWas = Size; Ticks = 0; } void Go(double A, double B, int64 Long); double Edge(double Mid, int32 Way, float T) const { return FMath::Clamp(Mid + Way * FMath::Lerp(WideWas, Wide, (double)T) / 2, -(double)Most, (double)Most); }
};
