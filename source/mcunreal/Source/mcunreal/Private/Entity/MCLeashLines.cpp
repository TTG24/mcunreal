// Port of c264 LeashFeatureRenderer.java, EntityRenderer.java leash extraction (:187-235) and FishingHookRenderer.java; see MCLeashLines.h for line cites.
#include "Entity/MCLeashLines.h"

#include <cmath>
#include <cstring>

// Mth SIN table (Mth.java:36-43): SIN[i] = (float)Math.sin(i / 10430.378350470453) with pinned quarter values.
static const float* MCLSinTable()
{
	static float SIN[65536];
	static bool bInit = false;
	if (!bInit)
	{
		for (int32 i = 0; i < 65536; ++i) SIN[i] = (float)std::sin(i / 10430.378350470453); // Mth.java:38
		SIN[0] = 0.0F; SIN[16384] = 1.0F; SIN[32768] = 0.0F; SIN[49152] = -1.0F; // Mth.java:40-42
		bInit = true;
	}
	return SIN;
}

// Mth.sin (Mth.java:56-58): table lookup, negative branch negates.
static float MCLSin(double I)
{
	const float* T = MCLSinTable();
	return I >= 0.0 ? T[(int64)(I * 10430.378350470453 + 0.5) & 65535] : -T[(int64)(-I * 10430.378350470453 + 0.5) & 65535];
}

// Mth.cos (Mth.java:60-62): same expression on |i| with quarter offset, both branches identical.
static float MCLCos(double I)
{
	return MCLSinTable()[(int64)((I >= 0.0 ? I : -I) * 10430.378350470453 + 16384.0 + 0.5) & 65535];
}

// Mth.lerp(float alpha, float p0, float p1) (Mth.java:540-542).
static float MCLerp(float Alpha, float P0, float P1) { return P0 + Alpha * (P1 - P0); }

// org.joml.Math.invsqrt via Mth.invSqrt (Mth.java:430-432): fast inverse sqrt bit trick + one Newton iteration.
static float MCLInvSqrt(float X)
{
	const float XHalf = 0.5F * X;
	int32 I;
	std::memcpy(&I, &X, 4);
	I = 0x5f3759df - (I >> 1);
	std::memcpy(&X, &I, 4);
	return X * (1.5F - XHalf * X * X);
}

// Vec3.yRot (Vec3.java:245-251): Mth table cos/sin of radians, x/z rotated, y kept; double component math.
static FVector MCLYRot(const FVector& V, float Radians)
{
	const float C = MCLCos(Radians), S = MCLSin(Radians);
	return FVector(V.X * (double)C + V.Z * (double)S, V.Y, V.Z * (double)C - V.X * (double)S);
}

// Vec3.xRot (Vec3.java:236-242): Mth table cos/sin, y/z rotated, x kept.
static FVector MCLXRot(const FVector& V, float Radians)
{
	const float C = MCLCos(Radians), S = MCLSin(Radians);
	return FVector(V.X, V.Y * (double)C + V.Z * (double)S, V.Z * (double)C - V.Y * (double)S);
}

void MCLeash_QuadOffsets(double FrontOffset, double FrontBack, double LeftRight, double Height, float BbWidth, float BbHeight, FVector Out[4])
{
	const double FrontOffsetScaled = FrontOffset * (double)BbWidth;   // Leashable.java:281 frontOffset * width
	const double FrontBackScaled = FrontBack * (double)BbWidth;       // Leashable.java:282
	const double LeftRightScaled = LeftRight * (double)BbWidth;       // Leashable.java:283
	const double HeightScaled = Height * (double)BbHeight;            // Leashable.java:284 height * entity.getBbHeight()
	Out[0] = FVector(-LeftRightScaled, HeightScaled, FrontBackScaled + FrontOffsetScaled);  // Leashable.java:286
	Out[1] = FVector(-LeftRightScaled, HeightScaled, -FrontBackScaled + FrontOffsetScaled); // Leashable.java:287
	Out[2] = FVector(LeftRightScaled, HeightScaled, -FrontBackScaled + FrontOffsetScaled);  // Leashable.java:288
	Out[3] = FVector(LeftRightScaled, HeightScaled, FrontBackScaled + FrontOffsetScaled);   // Leashable.java:289
}

int32 MCLeash_Extract(FMCLeashState Out[4], const FVector& EntityPos, float EntityYawOld, float EntityYaw, float PartialTicks, const FVector& AttachOffset,
	bool bLeasheeQuad, const FVector EntityQuad[4], const FVector& HolderPos, float HolderYawOld, float HolderYaw, bool bHolderQuad, const FVector HolderQuad[4],
	const FVector& RopeHoldPos, int32 StartBlockLight, int32 EndBlockLight, int32 StartSkyLight, int32 EndSkyLight)
{
	const float EntityYRot = MCLerp(PartialTicks, EntityYawOld, EntityYaw) * (float)(3.141592653589793 / 180.0); // EntityRenderer.java:189 preciseBodyRotation * PI/180
	const bool QuadConnection = bHolderQuad && bLeasheeQuad;                                        // EntityRenderer.java:197 supportQuadLeashAsHolder && supportQuadLeash
	const int32 LeashCount = QuadConnection ? 4 : 1;                                               // EntityRenderer.java:198
	if (QuadConnection)
	{
		const float RoperYRot = MCLerp(PartialTicks, HolderYawOld, HolderYaw) * (float)(3.141592653589793 / 180.0); // EntityRenderer.java:210
		for (int32 i = 0; i < LeashCount; ++i)                                                      // EntityRenderer.java:213
		{
			FMCLeashState& S = Out[i];
			S.Offset = MCLYRot(EntityQuad[i], -EntityYRot);                                         // EntityRenderer.java:215 yRot(-entityYRot)
			S.Start = EntityPos + S.Offset;                                                         // EntityRenderer.java:216
			S.End = HolderPos + MCLYRot(HolderQuad[i], -RoperYRot);                                 // EntityRenderer.java:217
			S.StartBlockLight = StartBlockLight; S.EndBlockLight = EndBlockLight;                    // EntityRenderer.java:218-219
			S.StartSkyLight = StartSkyLight; S.EndSkyLight = EndSkyLight;                            // EntityRenderer.java:220-221
			S.bSlack = false;                                                                       // EntityRenderer.java:222
		}
	}
	else
	{
		FMCLeashState& S = Out[0];
		S.Offset = MCLYRot(AttachOffset, -EntityYRot);                                              // EntityRenderer.java:226-227 attachOffset.yRot(-entityYRot)
		S.Start = EntityPos + S.Offset;                                                             // EntityRenderer.java:228
		S.End = RopeHoldPos;                                                                         // EntityRenderer.java:229 roper.getRopeHoldPosition(partialTicks)
		S.StartBlockLight = StartBlockLight; S.EndBlockLight = EndBlockLight;                        // EntityRenderer.java:230-231
		S.StartSkyLight = StartSkyLight; S.EndSkyLight = EndSkyLight;                                // EntityRenderer.java:232-233
		// bSlack untouched on the single path: stays the LeashState default true (EntityRenderState.java:55), no assignment at EntityRenderer.java:226-233
	}
	return LeashCount;
}

// setColor(r, g, b, 1.0F) per-channel packing (VertexConsumer.java:54-56): (int)(c * 255.0F), alpha 1.0F -> 255.
static FColor MCLColor(float R, float G, float B)
{
	return FColor((uint8)(int32)(R * 255.0F), (uint8)(int32)(G * 255.0F), (uint8)(int32)(B * 255.0F), 255);
}

// LeashFeatureRenderer.addVertexPair (:46-78); one pair = two strip vertices (:76-77).
static void MCLVertexPair(const FVector& Start, float DX, float DY, float DZ, float Fudge, float DXOff, float DZOff,
	int32 K, bool bBackwards, bool bSlack, float StartBlock, float EndBlock, float StartSky, float EndSky, TArray<FMCLineVert>& Out)
{
	const float Progress = K / 24.0F;                                                              // LeashFeatureRenderer.java:59
	const int32 Block = (int32)MCLerp(Progress, StartBlock, EndBlock);                             // :60 (int)Mth.lerp(progress, startBlockLight, endBlockLight)
	const int32 Sky = (int32)MCLerp(Progress, StartSky, EndSky);                                   // :61 (int)Mth.lerp(progress, startSkyLight, endSkyLight)
	const float ColorModifier = (K % 2 == (bBackwards ? 1 : 0)) ? 0.7F : 1.0F;                      // :63 k % 2 == (backwards ? 1 : 0)
	const float R = 0.5F * ColorModifier, G = 0.4F * ColorModifier, B = 0.3F * ColorModifier;       // :64-66
	const float X = DX * Progress;                                                                 // :67
	float Y;
	if (bSlack) Y = DY > 0.0F ? DY * Progress * Progress : DY - DY * (1.0F - Progress) * (1.0F - Progress); // :69-70 slack sag
	else Y = DY * Progress;                                                                        // :72
	const float Z = DZ * Progress;                                                                 // :75
	const FColor C = MCLColor(R, G, B);                                                             // :76-77 setColor(r, g, b, 1.0F)
	Out.Add({ Start + FVector((double)(X - DXOff), (double)(Y + Fudge), (double)(Z + DZOff)), C, (float)Block, (float)Sky });   // :76 addVertex(x - dxOff, y + fudge, z + dzOff)
	Out.Add({ Start + FVector((double)(X + DXOff), (double)(Y + 0.05F - Fudge), (double)(Z - DZOff)), C, (float)Block, (float)Sky }); // :77 addVertex(x + dxOff, y + 0.05F - fudge, z - dzOff)
}

void MCLeash_Build(const FVector& Start, const FVector& End, bool bSlack, float StartBlock, float EndBlock, float StartSky, float EndSky, TArray<FMCLineVert>& TriangleStrip)
{
	const float DX = (float)(End.X - Start.X);                                                     // LeashFeatureRenderer.java:29 (float)(end.x - start.x)
	const float DY = (float)(End.Y - Start.Y);                                                     // :30
	const float DZ = (float)(End.Z - Start.Z);                                                     // :31
	const float OffsetFactor = MCLInvSqrt(DX * DX + DZ * DZ) * 0.05F / 2.0F;                       // :32 Mth.invSqrt(dx*dx + dz*dz) * LEASH_WIDTH / 2
	const float DXOff = DZ * OffsetFactor;                                                         // :33
	const float DZOff = DX * OffsetFactor;                                                         // :34
	// pose.translate(offset) (:35) is already folded into Start/End by MCLeash_Extract (EntityRenderer.java:216,228)
	for (int32 K = 0; K <= 24; ++K) MCLVertexPair(Start, DX, DY, DZ, 0.05F, DXOff, DZOff, K, false, bSlack, StartBlock, EndBlock, StartSky, EndSky, TriangleStrip);  // :37-39 fudge 0.05F (LEASH_WIDTH :16)
	for (int32 K = 24; K >= 0; --K) MCLVertexPair(Start, DX, DY, DZ, 0.0F, DXOff, DZOff, K, true, bSlack, StartBlock, EndBlock, StartSky, EndSky, TriangleStrip);   // :41-43 backwards pass, fudge 0.0F
}

void MCFishing_Line(const FVector& HookToHand, TArray<FVector>& Points)
{
	const float XA = (float)HookToHand.X, YA = (float)HookToHand.Y, ZA = (float)HookToHand.Z;      // FishingHookRenderer.java:48-50 lineOriginOffset to float
	const int32 Steps = 16;                                                                        // :53 steps = 16
	for (int32 I = 0; I < 16; ++I)                                                                 // :55
	{
		const float A0 = (float)I / Steps;                                                         // :56 fraction(i, 16), fraction :96-98 (float)i / steps
		const float A1 = (float)(I + 1) / Steps;                                                   // :57 fraction(i + 1, 16)
		// stringVertex position (:121-123): x = xa * aa, y = ya * (aa * aa + aa) * 0.5F + 0.25F, z = za * aa
		Points.Add(FVector((double)(XA * A0), (double)(YA * (A0 * A0 + A0) * 0.5F + 0.25F), (double)(ZA * A0)));   // :58 stringVertex(a0, a1) position at aa = a0
		Points.Add(FVector((double)(XA * A1), (double)(YA * (A1 * A1 + A1) * 0.5F + 0.25F), (double)(ZA * A1)));   // :59 stringVertex(a1, a0) position at aa = a1
	}
}

void MCFishing_BobberPose(FMCPose& P, const FQuat& CameraQuatMC)
{
	P.Scale(0.5F, 0.5F, 0.5F); // FishingHookRenderer.java:39 scale(0.5F, 0.5F, 0.5F)
	// rotate(camera.orientation) (:40), right-multiplied M = M * R(q), same as MCRotQuat in MCProjectilePose.cpp:58-69
	const double X = CameraQuatMC.X, Y = CameraQuatMC.Y, Z = CameraQuatMC.Z, W = CameraQuatMC.W;
	const double R[3][3] = {
		{ 1 - 2 * (Y * Y + Z * Z), 2 * (X * Y - Z * W), 2 * (X * Z + Y * W) },
		{ 2 * (X * Y + Z * W), 1 - 2 * (X * X + Z * Z), 2 * (Y * Z - X * W) },
		{ 2 * (X * Z - Y * W), 2 * (Y * Z + X * W), 1 - 2 * (X * X + Y * Y) } };
	for (auto& Row : P.M) { const double x = Row[0], y = Row[1], z = Row[2];
		Row[0] = x * R[0][0] + y * R[1][0] + z * R[2][0];
		Row[1] = x * R[0][1] + y * R[1][1] + z * R[2][1];
		Row[2] = x * R[0][2] + y * R[1][2] + z * R[2][2]; }
}

void MCFishing_BobberQuad(const FMCPose& P, FVector OutPos[4], FVector2D OutUV[4])
{
	// vertex() (:100-109): addVertex(pose, x - 0.5F, y - 0.5F, 0.0F) with (x, y, u, v) per :42-45
	const float XY[4][2] = { { 0.0F, 0.0F }, { 1.0F, 0.0F }, { 1.0F, 1.0F }, { 0.0F, 1.0F } }; // FishingHookRenderer.java:42-45
	const float UV[4][2] = { { 0.0F, 1.0F }, { 1.0F, 1.0F }, { 1.0F, 0.0F }, { 0.0F, 0.0F } }; // setUv(u, v) :105
	for (int32 i = 0; i < 4; ++i)
	{
		OutPos[i] = P.Point(XY[i][0] - 0.5F, XY[i][1] - 0.5F, 0.0F); // :103
		OutUV[i] = FVector2D(UV[i][0], UV[i][1]);
	}
}

FVector MCFishing_HandPos(const FVector& EyePos, float Yaw, float BodyYaw, float PartialTicks, bool bCrouching, bool bRightArm, bool bFirstPerson,
	float Fov, float Swing, float PlayerScale, const FVector& CamFwd, const FVector& CamLeft, const FVector& CamUp, float ZNear, double AspectRatio)
{
	const int32 Invert = bRightArm ? 1 : -1;                                                       // FishingHookRenderer.java:71 getHoldingArm == RIGHT ? 1 : -1
	if (bFirstPerson)                                                                              // :72 isFirstPerson() && owner == Minecraft.player
	{
		const double ViewBobbingScale = 960.0 / (double)Fov;                                       // :73-74 fov intValue, VIEW_BOBBING_SCALE 960.0 (:24) / fov
		const float FovRad = Fov * (float)(3.141592653589793 / 180.0);                                          // Camera.java:438 fov * (float)(Math.PI / 180.0), float math
		const double PlaneHeight = std::tan((double)FovRad / 2.0) * (double)ZNear;                 // Camera.java:438 Math.tan(... / 2.0) * projection.zNear()
		const double PlaneWidth = PlaneHeight * AspectRatio;                                       // Camera.java:439 planeHeight * aspectRatio
		// NearPlane basis (Camera.java:440-442): forward = forwards * zNear, left = left * planeWidth, up = up * planeHeight;
		// getPointOnPlane(x, y) = forward + up * y - left * x (Camera.java:537-539) with x = invert * 0.525F, y = -0.1F (:78)
		FVector ViewVec = CamFwd * (double)ZNear + (CamUp * PlaneHeight) * (double)(-0.1F) - (CamLeft * PlaneWidth) * (double)(Invert * 0.525F);
		ViewVec *= ViewBobbingScale;                                                               // :79 .scale(viewBobbingScale)
		ViewVec = MCLYRot(ViewVec, Swing * 0.5F);                                                  // :80 .yRot(swing * 0.5F)
		ViewVec = MCLXRot(ViewVec, -Swing * 0.7F);                                                 // :81 .xRot(-swing * 0.7F)
		return EyePos + ViewVec;                                                                   // :82 owner.getEyePosition(partialTicks).add(viewVec)
	}
	const float OwnerYRot = MCLerp(PartialTicks, Yaw, BodyYaw) * (float)(3.141592653589793 / 180.0);             // :84 lerp(yBodyRotO, yBodyRot) * PI/180
	const double Sin = (double)MCLSin(OwnerYRot), Cos = (double)MCLCos(OwnerYRot);                 // :85-86 Mth.sin/cos of ownerYRot
	const double RightOffset = (double)Invert * 0.35 * (double)PlayerScale;                        // :88 invert * 0.35 * playerScale
	const double ForwardOffset = 0.8 * (double)PlayerScale;                                        // :89 0.8 * playerScale
	const float YOffset = bCrouching ? -0.1875F : 0.0F;                                             // :90 isCrouching ? -0.1875F : 0.0F
	return EyePos + FVector(                                                                   // :91-92 eyePosition.add(...)
		-Cos * RightOffset - Sin * ForwardOffset,                                                  // :92 x
		(double)YOffset - 0.45 * (double)PlayerScale,                                             // :92 yOffset - 0.45 * playerScale
		-Sin * RightOffset + Cos * ForwardOffset);                                                 // :92 z
}