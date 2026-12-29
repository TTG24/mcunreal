// Minecraft world border: server-side state (WorldBorder.java static/moving extent), the six Clientbound SetBorder*
// packets, client strip rendering (WorldBorderRenderer.java) and the Hud vignette border-warning strength.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

struct FMCWorldBorder
{
	// WorldBorder.java:31-38 field defaults (same values Reset() restores).
	double CenterX = 0, CenterZ = 0;      // :35-36
	int32 WarningTime = 15;               // :33
	int32 WarningBlocks = 5;              // :34
	int32 AbsoluteMaxSize = 29999984;     // :37
	double DamagePerBlock = 0.2;          // :31
	double SafeZone = 5.0;                // :32
	int64 GameTime = 0;                   // level game-time stand-in, advanced by Tick(); lerpBegin base (ClientPacketListener:1760)
	//
	bool bMoving = false;
	double Size = 5.999997E7F;            // :38
	double PreviousSize = 5.999997E7F;    // MovingBorderExtent :341-342 (size and previousSize start equal)
	// MovingBorderExtent fields :335-340
	double From = 0, To = 0, LerpDuration = 0;
	int64 LerpProgress = 0, LerpBegin = 0, LerpEnd = 0;

	// --- packets: wire order per packet ctor, apply order per ClientPacketListener handlers :1754-1793 ---
	void ReadInitialize(FMCReader& R);      // ClientboundInitializeBorderPacket :23-30
	void ReadCenter(FMCReader& R);          // ClientboundSetBorderCenterPacket :22-23
	void ReadLerpSize(FMCReader& R);        // ClientboundSetBorderLerpSizePacket :24-26
	void ReadSize(FMCReader& R);            // ClientboundSetBorderSizePacket :20
	void ReadWarningDelay(FMCReader& R);    // ClientboundSetBorderWarningDelayPacket :20
	void ReadWarningDistance(FMCReader& R); // ClientboundSetBorderWarningDistancePacket :20

	void Tick();   // WorldBorder.tick() :285-287 -> extent.update() :435-441
	void Reset();  // back to WorldBorder() field defaults :31-38

	double MinX(float Partial) const; // getMinX :127-133; MovingBorderExtent :357-363, StaticBorderExtent :508-510/:553
	double MaxX(float Partial) const; // getMaxX :143-149; :375-381, :513-515/:555
	double MinZ(float Partial) const; // getMinZ :135-141; :366-372, :518-520/:554
	double MaxZ(float Partial) const; // getMaxZ :151-157; :384-390, :523-525/:556
	double DistanceTo(double X, double Z) const; // getDistanceToBorder :104-112
	int32 StatusColor() const; // getStatus :123-125; BorderStatus.java:4-6; MovingBorderExtent :422-424, Static :533-535
	float VignetteBrightness(double X, double Z) const; // Hud.extractVignette :1019-1028 border warning strength 0..1

	struct FQuad { FVector P[4]; FVector2D UV[4]; };
	// extract :116-140 (alpha/tint) + prepare/rebuildWorldBorderBuffer :72-100,:142-155 (strips, uv scroll baked in).
	// Cam and quad P in Minecraft axes, absolute blocks; Y = Cam.Y +- DepthFar per halfHeightY :146.
	void Build(const FVector& Cam, float Partial, double RenderDistanceBlocks, double DepthFar, double NowMs, TArray<FQuad>& Out, float& OutAlpha, int32& OutColor) const;

	double CalculateSize() const; // MovingBorderExtent.calculateSize :401-404
	double LerpSpeed() const;     // :407-409 moving, :538-540 static
	double LerpTarget() const;    // :417-419 moving, :548-550 static
	void SetCenter(double X, double Z); // :167-170 (static extent recomputes its box on the fly)
	void SetSize(double S);       // setSize :190
	void LerpSizeBetween(double A, double B, int64 Ticks, int64 GameTimeNow); // :199-206 + MovingBorderExtent ctor :344-354
	static double Mlerp(double T, double P0, double P1) { return P0 + T * (P1 - P0); } // Mth.lerp Mth.java:568-570
};