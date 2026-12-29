#include "World/MCWorldBorder.h"

// Wire order: ClientboundInitializeBorderPacket.java:23-30. Apply order: ClientPacketListener.handleInitializeBorder :1754-1768.
void FMCWorldBorder::ReadInitialize(FMCReader& R)
{
	const double NewCenterX = R.ReadDouble(), NewCenterZ = R.ReadDouble(); // :23-24
	const double OldSize = R.ReadDouble(), NewSize = R.ReadDouble();       // :25-26
	const int64 LerpTime = R.ReadVarLong();                                // :27
	const int32 NewAbsoluteMaxSize = R.ReadVarInt();                       // :28
	const int32 PacketWarningBlocks = R.ReadVarInt();                      // :29
	const int32 PacketWarningTime = R.ReadVarInt();                        // :30
	SetCenter(NewCenterX, NewCenterZ);                                     // CPL:1757
	if (LerpTime > 0) LerpSizeBetween(OldSize, NewSize, LerpTime, GameTime); // CPL:1759-1760 level.getGameTime()
	else SetSize(NewSize);                                                 // CPL:1762
	AbsoluteMaxSize = NewAbsoluteMaxSize;                                  // CPL:1765
	WarningBlocks = PacketWarningBlocks;                                   // CPL:1766
	WarningTime = PacketWarningTime;                                       // CPL:1767
}

// ClientboundSetBorderCenterPacket.java:22-23; ClientPacketListener:1772.
void FMCWorldBorder::ReadCenter(FMCReader& R)
{
	const double X = R.ReadDouble(), Z = R.ReadDouble();
	SetCenter(X, Z);
}

// ClientboundSetBorderLerpSizePacket.java:24-26; ClientPacketListener:1777.
void FMCWorldBorder::ReadLerpSize(FMCReader& R)
{
	const double OldSize = R.ReadDouble(), NewSize = R.ReadDouble();
	const int64 LerpTime = R.ReadVarLong();
	LerpSizeBetween(OldSize, NewSize, LerpTime, GameTime);
}

// ClientboundSetBorderSizePacket.java:20; ClientPacketListener:1782.
void FMCWorldBorder::ReadSize(FMCReader& R)
{
	SetSize(R.ReadDouble());
}

// ClientboundSetBorderWarningDelayPacket.java:20; ClientPacketListener:1792 (packet field is warningDelay -> setWarningTime).
void FMCWorldBorder::ReadWarningDelay(FMCReader& R)
{
	WarningTime = R.ReadVarInt();
}

// ClientboundSetBorderWarningDistancePacket.java:20; ClientPacketListener:1787.
void FMCWorldBorder::ReadWarningDistance(FMCReader& R)
{
	WarningBlocks = R.ReadVarInt();
}

// WorldBorder.tick() :285-287 -> MovingBorderExtent.update() :435-441. GameTime stands in for level.getGameTime().
void FMCWorldBorder::Tick()
{
	++GameTime;
	if (!bMoving) return;                 // StaticBorderExtent.update() returns itself :582-584
	LerpProgress--;                       // :436
	PreviousSize = Size;                  // :437
	Size = CalculateSize();               // :438
	if (LerpProgress <= 0)                // :440 lerpProgress <
	{
		bMoving = false;
		Size = To;
		PreviousSize = To;
	}
}

// WorldBorder() field defaults :31-38.
void FMCWorldBorder::Reset()
{
	*this = FMCWorldBorder();
}

// MovingBorderExtent.calculateSize :401-404 (double division, progress < 1.0 test).
double FMCWorldBorder::CalculateSize() const
{
	const double Progress = (LerpDuration - (double)LerpProgress) / LerpDuration; // :402
	return Progress < 1.0 ? Mlerp(Progress, From, To) : To;                        // :403
}

// MovingBorderExtent.getLerpSpeed :407-409; StaticBorderExtent :538-540 returns 0.
double FMCWorldBorder::LerpSpeed() const
{
	return bMoving ? FMath::Abs(From - To) / (double)(LerpEnd - LerpBegin) : 0.0;
}

// MovingBorderExtent.getLerpTarget :417-419; StaticBorderExtent :548-550 returns size.
double FMCWorldBorder::LerpTarget() const
{
	return bMoving ? To : Size;
}

// WorldBorder.setCenter :167-169 (extent.onCenterChange :170 is a no-op here: the static box is computed on the fly).
void FMCWorldBorder::SetCenter(double X, double Z)
{
	CenterX = X;
	CenterZ = Z;
}

// WorldBorder.setSize :190
void FMCWorldBorder::SetSize(double S)
{
	bMoving = false;
	Size = S;
	PreviousSize = S;
}

// WorldBorder.lerpSizeBetween :199-200 + MovingBorderExtent ctor :344-354.
void FMCWorldBorder::LerpSizeBetween(double A, double B, int64 Ticks, int64 GameTimeNow)
{
	if (A == B) { SetSize(B); return; } // :200 from == to -> StaticBorderExtent(to)
	bMoving = true;
	From = A;                            // :335
	To = B;                              // :336
	LerpDuration = (double)Ticks;        // :339, :347
	LerpProgress = Ticks;                // :340, :348
	LerpBegin = GameTimeNow;             // :349
	LerpEnd = LerpBegin + Ticks;         // :350
	Size = PreviousSize = CalculateSize(); // :351-353
}

// getMinX :127-133; MovingBorderExtent.getMinX :357-363 clamps center - lerp(partial, previousSize, size)/2 to +-absoluteMaxSize.
// StaticBorderExtent.getMinX :508-510 returns the cached box (updateBox :553 uses size/2; PreviousSize == Size for static, so the
// unified formula is identical).
double FMCWorldBorder::MinX(float Partial) const
{
	const double S = bMoving ? Mlerp((double)Partial, PreviousSize, Size) : Size;
	return FMath::Clamp(CenterX - S / 2.0, -(double)AbsoluteMaxSize, (double)AbsoluteMaxSize);
}

// getMaxX :143-149; :375-381 / :513-515,:555.
double FMCWorldBorder::MaxX(float Partial) const
{
	const double S = bMoving ? Mlerp((double)Partial, PreviousSize, Size) : Size;
	return FMath::Clamp(CenterX + S / 2.0, -(double)AbsoluteMaxSize, (double)AbsoluteMaxSize);
}

// getMinZ :135-141; :366-372 / :518-520,:554.
double FMCWorldBorder::MinZ(float Partial) const
{
	const double S = bMoving ? Mlerp((double)Partial, PreviousSize, Size) : Size;
	return FMath::Clamp(CenterZ - S / 2.0, -(double)AbsoluteMaxSize, (double)AbsoluteMaxSize);
}

// getMaxZ :151-157; :384-390 / :523-525,:556.
double FMCWorldBorder::MaxZ(float Partial) const
{
	const double S = bMoving ? Mlerp((double)Partial, PreviousSize, Size) : Size;
	return FMath::Clamp(CenterZ + S / 2.0, -(double)AbsoluteMaxSize, (double)AbsoluteMaxSize);
}

// getDistanceToBorder :104-112: min of the four side distances, west/east first then north then south.
double FMCWorldBorder::DistanceTo(double X, double Z) const
{
	const double FromNorth = Z - MinZ(0.0F);   // :105
	const double FromSouth = MaxZ(0.0F) - Z;   // :106
	const double FromWest = X - MinX(0.0F);    // :107
	const double FromEast = MaxX(0.0F) - X;    // :108
	double Min = FMath::Min(FromWest, FromEast); // :109
	Min = FMath::Min(Min, FromNorth);            // :110
	return FMath::Min(Min, FromSouth);           // :111
}

// BorderStatus.java:4-6 colors; moving extent status :422-424 (to < from -> SHRINKING else GROWING), static :533-535 STATIONARY.
int32 FMCWorldBorder::StatusColor() const
{
	return bMoving ? (To < From ? 16724016 : 4259712) : 2138367;
}

// Hud.extractVignette :1019-1028: border warning strength fed into the vignette colour mix (Hud does the smoothing/colour).
float FMCWorldBorder::VignetteBrightness(double X, double Z) const
{
	const float DistToBorder = (float)DistanceTo(X, Z); // :1021 (float cast as in Java)
	const double MovingBlocksThreshold = FMath::Min(LerpSpeed() * (double)WarningTime, FMath::Abs(LerpTarget() - Size)); // :1022-1024
	const double WarningDistance = FMath::Max((double)WarningBlocks, MovingBlocksThreshold); // :1025
	if (DistToBorder < WarningDistance) return 1.0F - (float)(DistToBorder / WarningDistance); // :1026-1027
	return 0.0F; // :1019 default borderWarningStrength
}

// WorldBorderRenderer: extract :116-140 (state extent, alpha, tint), prepare :142-155 and rebuildWorldBorderBuffer :62-114
// (strip bounds, u0/u1, v0/v1). Absolute MC coords: X = minX + localX, Z = minZ + localZ, Y = camY +- halfHeightY.
// The uv scroll (TextureMat translation :176, :182) is baked into the UVs. Quad order matches the vertex buffer :85-100:
// south (z = borderMaxZ), west (x = minX), north (z = minZ), east (x = borderMaxX).
void FMCWorldBorder::Build(const FVector& Cam, float Partial, double RenderDistanceBlocks, double DepthFar, double NowMs, TArray<FQuad>& Out, float& OutAlpha, int32& OutColor) const
{
	const double BMinX = MinX(Partial), BMaxX = MaxX(Partial), BMinZ = MinZ(Partial), BMaxZ = MaxZ(Partial); // extract :119-122
	// extract :123-132: near a side (first group, OR of negated comparisons) and inside the border box expanded by renderDistance.
	const bool bNearSide = Cam.X >= BMaxX - RenderDistanceBlocks || Cam.X <= BMinX + RenderDistanceBlocks
		|| Cam.Z >= BMaxZ - RenderDistanceBlocks || Cam.Z <= BMinZ + RenderDistanceBlocks;
	const bool bInBox = Cam.X >= BMinX - RenderDistanceBlocks && Cam.X <= BMaxX + RenderDistanceBlocks
		&& Cam.Z >= BMinZ - RenderDistanceBlocks && Cam.Z <= BMaxZ + RenderDistanceBlocks;
	double Alpha = 0.0;
	if (bNearSide && bInBox)
	{
		Alpha = 1.0 - DistanceTo(Cam.X, Cam.Z) / RenderDistanceBlocks; // :133 alpha by distance
		Alpha = FMath::Pow(Alpha, 4.0);                                // :134
		Alpha = FMath::Clamp(Alpha, 0.0, 1.0);                         // :135
	}
	OutAlpha = (float)Alpha;      // :138 alpha = 0.0 when the camera is outside
	OutColor = StatusColor();     // :136 tint = border.getStatus().getColor()
	Out.Reset();
	if (Alpha <= 0.0) return;     // prepare :143 skips the whole draw

	// rebuildWorldBorderBuffer :72-83. RENDERING_OFFSET = 0.01 (:37). Mth.floor/Mth.ceil truncate toward +-inf as ints (:76-81).
	const double BorderMinX = BMinX + 0.01, BorderMaxX = BMaxX - 0.01, BorderMinZ = BMinZ + 0.01, BorderMaxZ = BMaxZ - 0.01; // :72-75
	const double MinZ = FMath::Max((double)FMath::FloorToInt(Cam.Z - RenderDistanceBlocks), BorderMinZ); // :76
	const double MaxZ = FMath::Min((double)FMath::CeilToInt(Cam.Z + RenderDistanceBlocks), BorderMaxZ); // :77
	const double MinX = FMath::Max((double)FMath::FloorToInt(Cam.X - RenderDistanceBlocks), BorderMinX); // :80
	const double MaxX = FMath::Min((double)FMath::CeilToInt(Cam.X + RenderDistanceBlocks), BorderMaxX); // :81
	const float U0Z = (float)(FMath::FloorToInt(MinZ) & 1) * 0.5F; // :78 (Mth.floor(minZ) & 1) * 0.5F
	const float U1Z = (float)(MaxZ - MinZ) / 2.0F;                 // :79
	const float U0X = (float)(FMath::FloorToInt(MinX) & 1) * 0.5F; // :82
	const float U1X = (float)(MaxX - MinX) / 2.0F;                 // :83
	const float HalfHeightY = (float)DepthFar;                     // prepare :146
	const float V0 = (float)(-(Cam.Y * 0.5 - (double)FMath::FloorToDouble(Cam.Y * 0.5))); // :147 v0 = -Mth.frac(camY*0.5), Mth.frac Mth.java:312-314
	const float V1 = V0 + HalfHeightY;                             // :148
	const float Scroll = (float)((int64)NowMs % 3000) / 3000.0F;   // :176 offset = millis % 3000 / 3000 (uv scroll via TextureMat :182)
	const double YBot = Cam.Y - HalfHeightY, YTop = Cam.Y + HalfHeightY; // local y = +-halfHeightY (:85-100), world = camY + y
	FQuad Q;
	// Quad 0, south wall at z = borderMaxZ (:85-88): bottom verts use v1, top verts use v0.
	Q.P[0] = FVector(MinX, YBot, BorderMaxZ); Q.UV[0] = FVector2D(U0X + Scroll, V1 + Scroll);
	Q.P[1] = FVector(MaxX, YBot, BorderMaxZ); Q.UV[1] = FVector2D(U1X + U0X + Scroll, V1 + Scroll);
	Q.P[2] = FVector(MaxX, YTop, BorderMaxZ); Q.UV[2] = FVector2D(U1X + U0X + Scroll, V0 + Scroll);
	Q.P[3] = FVector(MinX, YTop, BorderMaxZ); Q.UV[3] = FVector2D(U0X + Scroll, V0 + Scroll);
	Out.Add(Q);
	// Quad 1, west wall at x = minX (:89-92).
	Q.P[0] = FVector(MinX, YBot, MinZ); Q.UV[0] = FVector2D(U0Z + Scroll, V1 + Scroll);
	Q.P[1] = FVector(MinX, YBot, MaxZ); Q.UV[1] = FVector2D(U1Z + U0Z + Scroll, V1 + Scroll);
	Q.P[2] = FVector(MinX, YTop, MaxZ); Q.UV[2] = FVector2D(U1Z + U0Z + Scroll, V0 + Scroll);
	Q.P[3] = FVector(MinX, YTop, MinZ); Q.UV[3] = FVector2D(U0Z + Scroll, V0 + Scroll);
	Out.Add(Q);
	// Quad 2, north wall at z = minZ (:93-96); Java vertex order starts at the maxX-minX end.
	Q.P[0] = FVector(MaxX, YBot, MinZ); Q.UV[0] = FVector2D(U0X + Scroll, V1 + Scroll);
	Q.P[1] = FVector(MinX, YBot, MinZ); Q.UV[1] = FVector2D(U1X + U0X + Scroll, V1 + Scroll);
	Q.P[2] = FVector(MinX, YTop, MinZ); Q.UV[2] = FVector2D(U1X + U0X + Scroll, V0 + Scroll);
	Q.P[3] = FVector(MaxX, YTop, MinZ); Q.UV[3] = FVector2D(U0X + Scroll, V0 + Scroll);
	Out.Add(Q);
	// Quad 3, east wall at x = borderMaxX (:97-100).
	Q.P[0] = FVector(BorderMaxX, YBot, MaxZ); Q.UV[0] = FVector2D(U0Z + Scroll, V1 + Scroll);
	Q.P[1] = FVector(BorderMaxX, YBot, MinZ); Q.UV[1] = FVector2D(U1Z + U0Z + Scroll, V1 + Scroll);
	Q.P[2] = FVector(BorderMaxX, YTop, MinZ); Q.UV[2] = FVector2D(U1Z + U0Z + Scroll, V0 + Scroll);
	Q.P[3] = FVector(BorderMaxX, YTop, MaxZ); Q.UV[3] = FVector2D(U0Z + Scroll, V0 + Scroll);
	Out.Add(Q);
}