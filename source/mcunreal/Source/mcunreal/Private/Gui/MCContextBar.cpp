// MCContextBar.cpp — the contextual bar above the hotbar (MC 26.4). Java sources cited inline; see MCContextBar.h.
#include "Gui/MCContextBar.h"

#include "Gui/MCRichText.h"
#include "Gui/MCTooltip.h"
#include "Net/MCBuffer.h"

#include <cmath>
#include <limits>

namespace
{
	// ---- Mth.java ports ----

	// Mth.wrapDegrees(float) (Mth.java:206-215): angle % 360, then >= 180 -= 360, < -180 += 360.
	float MC_WrapDegrees(float Angle)
	{
		float Normalized = std::fmod(Angle, 360.0F);
		if (Normalized >= 180.0F) { Normalized -= 360.0F; }
		if (Normalized < -180.0F) { Normalized += 360.0F; }
		return Normalized;
	}

	// Mth.degreesDifference(from, to) = wrapDegrees(to - from) (Mth.java:245-247).
	float MC_DegreesDifference(float FromAngle, float ToAngle) { return MC_WrapDegrees(ToAngle - FromAngle); }

	// Mth.fastInvSqrt(double) (Mth.java:439-445): bit-trick initial guess + one Newton step.
	double MC_FastInvSqrt(double X)
	{
		const double XHalf = 0.5 * X;
		uint64 Bits;
		FMemory::Memcpy(&Bits, &X, 8);
		Bits = 6910469410427058090ULL - (Bits >> 1);
		double Guess;
		FMemory::Memcpy(&Guess, &Bits, 8);
		return Guess * (1.5 - XHalf * Guess * Guess);
	}

	// Mth.atan2 (Mth.java:381-427): table-based approximation, NOT Math.atan2. ASIN_TAB/COS_TAB built in Mth's static init (Mth.java:784-791).
	double MC_MthAtan2(double Y, double X)
	{
		static double ASIN_TAB[257];
		static double COS_TAB[257];
		static bool bTabBuilt = false;
		if (!bTabBuilt)
		{
			for (int32 Ind = 0; Ind < 257; ++Ind)
			{
				const double V = Ind / 256.0;               // Mth.java:786
				const double AsinV = FMath::Asin(V);        // :787
				COS_TAB[Ind] = FMath::Cos(AsinV);           // COS_TAB[ind] = Math.cos(asinv) (:788)
				ASIN_TAB[Ind] = AsinV;                      // ASIN_TAB[ind] = asinv (:789)
			}
			bTabBuilt = true;
		}

		const double D2 = X * X + Y * Y;
		if (std::isnan(D2)) { return std::numeric_limits<double>::quiet_NaN(); } // Double.isNaN(d2) -> Double.NaN (:383-385)

		bool bNegY = Y < 0.0;
		if (bNegY) { Y = -Y; }
		bool bNegX = X < 0.0;
		if (bNegX) { X = -X; }
		const bool bSteep = Y > X;
		if (bSteep) { const double T = X; X = Y; Y = T; }

		const double RInv = MC_FastInvSqrt(D2);
		X *= RInv;
		Y *= RInv;
		const double FracBias = 17592186044416.0; // FRAC_BIAS = Double.longBitsToDouble(4805340802404319232L) (Mth.java:52)
		const double Yp = FracBias + Y;
		uint64 YpBits;
		FMemory::Memcpy(&YpBits, &Yp, 8);
		int32 Index = (int32)(YpBits & 0xFFFFFFFFULL); // (int)Double.doubleToRawLongBits(yp) = low 32 bits = floor(y * 256) (:408)
		if (Index > 256) { Index = 256; }              // guard: Java would ArrayIndexOutOfBounds; rinv epsilon can push y just past 1.0
		const double Phi = ASIN_TAB[Index];
		const double CPhi = COS_TAB[Index];
		const double SPhi = Yp - FracBias;
		const double Sd = Y * CPhi - X * SPhi;
		const double D = (6.0 + Sd * Sd) * Sd * 0.16666666666666666;
		double Theta = Phi + D;
		if (bSteep) { Theta = (UE_DOUBLE_PI / 2) - Theta; }
		if (bNegX) { Theta = UE_DOUBLE_PI - Theta; }
		if (bNegY) { Theta = -Theta; }
		return Theta;
	}

	// ---- ARGB.java ports ----

	// ARGB.color(alpha, red, green, blue) (ARGB.java:70-72): opaque alpha makes the int NEGATIVE.
	int32 MC_Color(int32 A, int32 R, int32 G, int32 B) { return ((A & 0xFF) << 24) | ((R & 0xFF) << 16) | ((G & 0xFF) << 8) | (B & 0xFF); }

	// Java Math.round(float) = (int)Math.floor(a + 0.5f) (Math.java:1393-1395).
	int32 MC_Round(float V) { return FMath::FloorToInt(V + 0.5F); }

	// ARGB.setBrightness(color, brightness) (ARGB.java:373-452): HSV rescale keeping alpha; locator dot colour fallback (LocatorBar.java:54-57).
	int32 MC_SetBrightness(int32 Color, float Brightness)
	{
		int32 Red = (Color >> 16) & 0xFF;    // ARGB.red (ARGB.java:56-58)
		int32 Green = (Color >> 8) & 0xFF;   // ARGB.green
		int32 Blue = Color & 0xFF;           // ARGB.blue
		const int32 Alpha = (Color >> 24) & 0xFF; // ARGB.alpha
		const int32 RgbMax = FMath::Max(FMath::Max(Red, Green), Blue);   // Math.max(Math.max(red, green), blue) (:379)
		const int32 RgbMin = FMath::Min(FMath::Min(Red, Green), Blue);   // Math.min(Math.min(red, green), blue) (:380)
		const float RgbConstantRange = RgbMax - RgbMin;                  // :381
		const float Saturation = RgbMax != 0 ? RgbConstantRange / RgbMax : 0.0F; // (:382-386)
		float Hue = 0.0F;
		if (Saturation != 0.0F)
		{
			const float ConstantRed = (RgbMax - Red) / RgbConstantRange;    // (:389)
			const float ConstantGreen = (RgbMax - Green) / RgbConstantRange; // (:390)
			const float ConstantBlue = (RgbMax - Blue) / RgbConstantRange;   // (:391)
			if (Red == RgbMax) { Hue = ConstantBlue - ConstantGreen; }       // (:392-393)
			else if (Green == RgbMax) { Hue = 2.0F + ConstantRed - ConstantBlue; } // (:394-395)
			else { Hue = 4.0F + ConstantGreen - ConstantRed; }               // (:396-397)
			Hue /= 6.0F;                                                     // (:399)
			if (Hue < 0.0F) { Hue++; }                                        // (:400-402)
		}
		if (Saturation == 0.0F)
		{
			Red = Green = Blue = MC_Round(Brightness * 255.0F); // grey: Math.round(brightness * 255.0F) (:405-407)
			return MC_Color(Alpha, Red, Green, Blue);
		}
		const float ColorWheelSegment = (Hue - (float)FMath::Floor(Hue)) * 6.0F;               // (hue - (float)Math.floor(hue)) * 6.0F (:409)
		const float ColorWheelOffset = ColorWheelSegment - (float)FMath::Floor(ColorWheelSegment); // (:410)
		const float PrimaryColor = Brightness * (1.0F - Saturation);                            // (:411)
		const float SecondaryColor = Brightness * (1.0F - Saturation * ColorWheelOffset);       // (:412)
		const float TertiaryColor = Brightness * (1.0F - Saturation * (1.0F - ColorWheelOffset)); // (:413)
		switch ((int32)ColorWheelSegment)
		{
		case 0: Red = MC_Round(Brightness * 255.0F); Green = MC_Round(TertiaryColor * 255.0F); Blue = MC_Round(PrimaryColor * 255.0F); break;      // (:415-418)
		case 1: Red = MC_Round(SecondaryColor * 255.0F); Green = MC_Round(Brightness * 255.0F); Blue = MC_Round(PrimaryColor * 255.0F); break;   // (:420-423)
		case 2: Red = MC_Round(PrimaryColor * 255.0F); Green = MC_Round(Brightness * 255.0F); Blue = MC_Round(TertiaryColor * 255.0F); break;    // (:425-428)
		case 3: Red = MC_Round(PrimaryColor * 255.0F); Green = MC_Round(SecondaryColor * 255.0F); Blue = MC_Round(Brightness * 255.0F); break;   // (:430-433)
		case 4: Red = MC_Round(TertiaryColor * 255.0F); Green = MC_Round(PrimaryColor * 255.0F); Blue = MC_Round(Brightness * 255.0F); break;    // (:435-438)
		default: Red = MC_Round(Brightness * 255.0F); Green = MC_Round(PrimaryColor * 255.0F); Blue = MC_Round(SecondaryColor * 255.0F); break; // case 5 (:440-443)
		}
		return MC_Color(Alpha, Red, Green, Blue);
	}

	// ARGB.color(255, hash) = (255 << 24) | (hash & 0xFFFFFF) (ARGB.java:284-286). Negative int when opaque.
	int32 MC_ColorFromHash(int32 Hash) { return (255 << 24) | (Hash & 0xFFFFFF); }

	// UUID.hashCode = (int)(most >>> 32) ^ (int)most ^ (int)(least >>> 32) ^ (int)least = A ^ B ^ C ^ D for FGuid (A,B most; C,D least).
	int32 MC_UuidHash(const FGuid& G) { return (int32)G.A ^ (int32)G.B ^ (int32)G.C ^ (int32)G.D; }

	// String.hashCode: h = 31 * h + c over UTF-16 chars, int32 wrap (String.java:3743-3750).
	int32 MC_StringHash(const FString& S)
	{
		int32 H = 0;
		for (int32 i = 0; i < S.Len(); ++i) { H = 31 * H + (int32)S[i]; }
		return H;
	}

	// ---- waypoint geometry (TrackedWaypoint.java) ----

	enum class EPitchDir : uint8 { None, Up, Down }; // TrackedWaypoint.PitchDirection NONE, UP, DOWN

	// Entity.distanceToSqr(Vec3): squared double distance to a point.
	double MC_DistSq(double Ax, double Ay, double Az, double Bx, double By, double Bz)
	{
		const double DX = Ax - Bx, DY = Ay - By, DZ = Az - Bz;
		return DX * DX + DY * DY + DZ * DZ;
	}

	// Vec3iWaypoint.position (TrackedWaypoint.java): entity-id waypoint uses the entity's eye position when
	// e.blockPosition().distManhattan(vector) <= 3, else Vec3.atCenterOf(vector) (block centre, +0.5 each axis, Vec3.java:53-55).
	void MC_Vec3iWaypointPosition(const FMCWaypoint& W, const FMCContextInput& In, double& Px, double& Py, double& Pz)
	{
		if (W.bIsUuid)
		{
			for (const FMCContextEntity& E : In.Entities) // identifier.left().map(level::getEntity): absent entity falls through to block centre
			{
				if (E.Id == W.Id)
				{
					// Vec3i.distManhattan (Vec3i.java:219-224): float abs diffs of int coords, (int) truncates the sum.
					const float XD = FMath::Abs((float)(E.BlockX - W.X));
					const float YD = FMath::Abs((float)(E.BlockY - W.Y));
					const float ZD = FMath::Abs((float)(E.BlockZ - W.Z));
					if ((int32)(XD + YD + ZD) <= 3) { Px = E.EyeX; Py = E.EyeY; Pz = E.EyeZ; return; } // > 3 -> null -> orElseGet(atCenterOf)
					break;
				}
			}
		}
		Px = W.X + 0.5;
		Py = W.Y + 0.5;
		Pz = W.Z + 0.5;
	}

	// TrackedWaypoint.distanceSquared: Vec3i -> block centre; Chunk -> middle block
	double MC_DistanceSquared(const FMCWaypoint& W, const FMCContextInput& In)
	{
		switch (W.Type)
		{
		case 1: // Vec3iWaypoint: fromEntity.distanceToSqr
			return MC_DistSq(In.CamX, In.CamY, In.CamZ, W.X + 0.5, W.Y + 0.5, W.Z + 0.5);
		case 2: // ChunkWaypoint: middle block at fromEntity.getBlockY() = blockPosition.getY() = Mth.floor(getY()) (Entity.java:3913-3915)
			{
				const int32 Y = FMath::FloorToInt(In.CamY);
				return MC_DistSq(In.CamX, In.CamY, In.CamZ, W.ChunkX * 16 + 8 + 0.5, Y + 0.5, W.ChunkZ * 16 + 8 + 0.5); // getMiddleBlockX/Z = sectionToBlockCoord(x, 8) = x * 16 + 8 (ChunkPos.java:156-161)
			}
		default: // AzimuthWaypoint / EmptyWaypoint: Double.POSITIVE_INFINITY
			return std::numeric_limits<double>::infinity();
		}
	}

	// TrackedWaypoint.yawAngleToCamera. Azimuth: degreesDifference(camera.yaw(), angle * 180/PI) (float math).
	// Vec3i/Chunk: direction = camera.position().subtract(pos).rotateClockwise90() (Vec3.java:263-265: (-z, y, x)),
	// waypointAngle = (float)Mth.atan2(direction.z, direction.x) * 180/PI, degreesDifference(camera.yaw(), waypointAngle).
	// Empty: Double.NaN.
	double MC_YawAngleToCamera(const FMCWaypoint& W, const FMCContextInput& In)
	{
		if (W.Type == 0) { return std::numeric_limits<double>::quiet_NaN(); } // EmptyWaypoint.yawAngleToCamera = Double.NaN
		if (W.Type == 3) // AzimuthWaypoint: this.angle * (180.0F / (float)Math.PI), float multiply
		{
			const float WaypointAngle = W.Azimuth * (180.0F / (float)UE_DOUBLE_PI);
			return MC_DegreesDifference(In.CamYaw, WaypointAngle);
		}
		double Px = 0, Py = 0, Pz = 0;
		if (W.Type == 2)
		{
			// ChunkWaypoint.yawAngleToCamera: camera.position().y() is the MAIN CAMERA y (TrackedWaypoint.Camera), (int) truncates toward zero.
			const int32 Y = (int32)In.ViewY;
			Px = W.ChunkX * 16 + 8 + 0.5;
			Py = Y + 0.5;
			Pz = W.ChunkZ * 16 + 8 + 0.5;
		}
		else
		{
			MC_Vec3iWaypointPosition(W, In, Px, Py, Pz);
		}
		const double Dx = In.ViewX - Px, Dy = In.ViewY - Py, Dz = In.ViewZ - Pz; // camera.position().subtract(pos)
		// rotateClockwise90: (-z, y, x), so direction.z = Dx and direction.x = -Dz.
		const float WaypointAngle = (float)MC_MthAtan2(Dx, -Dz) * (180.0F / (float)UE_DOUBLE_PI);
		return MC_DegreesDifference(In.CamYaw, WaypointAngle);
	}

	// GameRenderer.projectHorizonToScreen (GameRenderer.java:791-803): +-infinity at pitch +-90, else tan(xRot * PI/180) / tan(fov / 2 * PI/180).
	double MC_ProjectHorizonToScreen(const FMCContextInput& In)
	{
		const float XRot = In.CamPitch;
		if (XRot <= -90.0F) { return -std::numeric_limits<double>::infinity(); } // xRot <= -90.0F -> NEGATIVE_INFINITY
		if (XRot >= 90.0F) { return std::numeric_limits<double>::infinity(); }   // xRot >= 90.0F -> POSITIVE_INFINITY
		// float products promoted to double for Math.tan.
		return std::tan((double)(XRot * (float)(UE_DOUBLE_PI / 180.0))) / std::tan((double)(In.Fov / 2.0F * (float)(UE_DOUBLE_PI / 180.0)));
	}

	// TrackedWaypoint.pitchDirectionToCamera. Azimuth/Chunk use projectHorizonToScreen; Empty returns NONE;
	// Vec3i projects the point: view = conjugate of rotationYXZ(PI - yRotRad, -xRotRad, 0) (Camera.java:353, 391-397)
	// = Rx(xRotRad) * Ry(yRotRad - PI); projection swaps near/far: setPerspective(fovRad, aspect, near = depthFar, far = 0.05, zZeroToOne)
	// (Projection.java:63-74, Camera.java:94/105), JOML w = -vz, transformProject divides by w (GameRenderer.java:783-789).
	EPitchDir MC_PitchDirection(const FMCWaypoint& W, const FMCContextInput& In)
	{
		if (W.Type == 0) { return EPitchDir::None; } // EmptyWaypoint.pitchDirectionToCamera = NONE
		if (W.Type != 1) // AzimuthWaypoint / ChunkWaypoint
		{
			const double Horizon = MC_ProjectHorizonToScreen(In);
			if (Horizon < -1.0) { return EPitchDir::Down; }
			return Horizon > 1.0 ? EPitchDir::Up : EPitchDir::None;
		}

		double Px = 0, Py = 0, Pz = 0;
		MC_Vec3iWaypointPosition(W, In, Px, Py, Pz);
		const float DX = (float)(Px - In.ViewX), DY = (float)(Py - In.ViewY), DZ = (float)(Pz - In.ViewZ);
		const float YawRad = In.CamYaw * (float)(UE_DOUBLE_PI / 180.0);
		const float Phi = YawRad - (float)UE_DOUBLE_PI;                                  // Ry(yaw - PI) part of the conjugated view rotation
		const float X1 = FMath::Cos(Phi) * DX + FMath::Sin(Phi) * DZ;            // Ry(phi): x' = cos*x + sin*z
		const float Y1 = DY;
		const float Z1 = -FMath::Sin(Phi) * DX + FMath::Cos(Phi) * DZ;           // Ry(phi): z' = -sin*x + cos*z
		const float Theta = In.CamPitch * (float)(UE_DOUBLE_PI / 180.0);                 // Rx(xRot) part
		const float VX = X1;
		const float VY = FMath::Cos(Theta) * Y1 - FMath::Sin(Theta) * Z1;        // Rx(theta): y' = cos*y - sin*z
		const float VZ = FMath::Sin(Theta) * Y1 + FMath::Cos(Theta) * Z1;        // Rx(theta): z' = sin*y + cos*z
		const float ZRange = In.DepthFar - 0.05F;                                // zRange = zNear - zFar with swapped near = depthFar, far = 0.05 (Projection.java:70-73)
		const float M22 = 0.05F / ZRange;                                        // JOML setPerspective m[2][2] = zFar / zRange (zZeroToOne)
		const float M23 = In.DepthFar * 0.05F / ZRange;                          // JOML setPerspective m[2][3] = zNear * zFar / zRange (zZeroToOne)
		const float WClip = -VZ;                                                 // JOML m[3][2] = -1: clip.w = -vz (forward is -z)
		const float YScale = 1.0F / FMath::Tan(In.Fov * (float)(UE_DOUBLE_PI / 180.0) * 0.5F); // JOML yScale = 1 / tan(fovy / 2)
		const float ZNdc = (M22 * VZ + M23) / WClip;                             // transformProject: divide by w
		const float YNdc = YScale * VY / WClip;
		const bool bBehindCamera = ZNdc > 1.0F;                                  // isBehindCamera = pointOnScreen.z > 1.0 (with the swapped near/far this is points within ~5 cm of the camera)
		const float YInFront = bBehindCamera ? -YNdc : YNdc;                     // yInFrontOfCamera = isBehindCamera ? -pointOnScreen.y : pointOnScreen.y
		if (YInFront < -1.0F) { return EPitchDir::Down; }
		if (YInFront > 1.0F) { return EPitchDir::Up; }
		if (bBehindCamera)
		{
			if (YNdc > 0.0F) { return EPitchDir::Up; }
			if (YNdc < 0.0F) { return EPitchDir::Down; }
		}
		return EPitchDir::None;
	}

	// ---- WaypointStyle (c264/net/minecraft/client/resources/WaypointStyle.java) ----

	// WaypointStyle.sprite(distance) (:52-68): first below near, last at/above far, size 1 -> first, size 3 -> middle,
	// else Mth.lerpInt((distance - near) / (far - near) float division, 1, size - 1) = 1 + floor(alpha * (size - 2)) (Mth.java:531-533).
	const FString& MC_StyleSprite(const FMCWaypointStyle& Style, float Distance)
	{
		const int32 Num = Style.Sprites.Num();
		if (Num == 0) { static const FString Empty; return Empty; } // Java validate() requires nonEmptyList; guard anyway
		if (Distance < (float)Style.NearDistance) { return Style.Sprites[0]; }
		if (Distance >= (float)Style.FarDistance) { return Style.Sprites[Num - 1]; }
		if (Num == 1) { return Style.Sprites[0]; }
		if (Num == 3) { return Style.Sprites[1]; }
		const float Alpha = (Distance - (float)Style.NearDistance) / (float)(Style.FarDistance - Style.NearDistance);
		const int32 Index = 1 + FMath::FloorToInt(Alpha * (Num - 2)); // Mth.lerpInt(alpha, 1, size - 1)
		return Style.Sprites[FMath::Clamp(Index, 0, Num - 1)];
	}

	// Player.getXpNeededForNextLevel (Player.java:1561-1567).
	int32 MC_XpNeededForNextLevel(int32 Level)
	{
		if (Level >= 30) { return 112 + (Level - 30) * 9; }
		return Level >= 15 ? 37 + (Level - 15) * 5 : 7 + Level * 2;
	}

	// Either<UUID, String> equality for the store key (ClientWaypointManager.java: track put / untrack remove / update get).
	int32 MC_FindWaypointIndex(const TArray<FMCWaypoint>& Arr, const FMCWaypoint& Key)
	{
		for (int32 i = 0; i < Arr.Num(); ++i)
		{
			const FMCWaypoint& W = Arr[i];
			if (W.bIsUuid != Key.bIsUuid) { continue; }
			if (W.bIsUuid ? W.Id == Key.Id : W.Name == Key.Name) { return i; }
		}
		return INDEX_NONE;
	}
}

// ClientboundTrackedWaypointPacket body: Operation varint (WRAP over ids 0,1,2) then TrackedWaypoint, applied to the store.
void FMCWaypoints::Read(FMCReader& R)
{
	const int32 RawOp = R.ReadVarInt();
	const int32 Op = ((RawOp % 3) + 3) % 3; // Operation.STREAM_CODEC = enumCodec(TRACK=0, UNTRACK=1, UPDATE=2, WRAP) (ClientboundTrackedWaypointPacket.java:57-59); Mth.positiveModulo(id, 3) (ByIdMap.java:75)

	FMCWaypoint W;
	// TrackedWaypoint.read (TrackedWaypoint.java: readEither, then Icon.STREAM_CODEC, then readEnum(type), then contents).
	W.bIsUuid = R.ReadBool(); // FriendlyByteBuf.readEither: boolean left flag (:155-157)
	if (W.bIsUuid) { W.Id = R.ReadUUID(); } // left: UUIDUtil.STREAM_CODEC, two big-endian longs
	else { W.Name = R.ReadUtf(); }          // right: FriendlyByteBuf.writeUtf

	// Waypoint.Icon.STREAM_CODEC (Waypoint.java:43-49): style ResourceKey = Identifier STRING_UTF8 (Identifier.java:20), then optional(RGB_COLOR).
	W.Style = R.ReadUtf();
	W.bHasColor = R.ReadBool(); // ByteBufCodecs.optional (ByteBufCodecs.java:412-416)
	if (W.bHasColor)
	{
		const uint8 R8 = R.ReadUByte(), G8 = R.ReadUByte(), B8 = R.ReadUByte(); // RGB_COLOR decodes three BYTES, not a VarInt (ByteBufCodecs.java:259-263)
		W.Color = MC_Color(255, (int32)R8, (int32)G8, (int32)B8);               // ARGB.color(255, r, g, b) (ARGB.java:70-72)
	}

	const int32 TypeVar = R.ReadVarInt(); // readEnum = enumConstants[readVarInt()] (FriendlyByteBuf.java:375-377)
	W.Type = FMath::Clamp(TypeVar, 0, 3); // ordinal order EMPTY=0, VEC3I=1, CHUNK=2, AZIMUTH=3 (TrackedWaypoint.java Type enum); Java would throw out of range
	switch (W.Type)
	{
	case 0: break;                                          // EMPTY: writeContents is empty (EmptyWaypoint)
	case 1: W.X = R.ReadVarInt(); W.Y = R.ReadVarInt(); W.Z = R.ReadVarInt(); break; // Vec3iWaypoint: three VarInts
	case 2: W.ChunkX = R.ReadVarInt(); W.ChunkZ = R.ReadVarInt(); break;             // ChunkWaypoint: two VarInts
	default: W.Azimuth = R.ReadFloat(); break;                                     // AzimuthWaypoint: float radians
	}

	// Apply per ClientWaypointManager (ClientWaypointManager.java:16-27).
	switch (Op)
	{
	case 0: // trackWaypoint: waypoints.put(waypoint.id(), waypoint) — replace by key or append
		{
			const int32 Existing = MC_FindWaypointIndex(Waypoints, W);
			if (Existing != INDEX_NONE) { Waypoints[Existing] = MoveTemp(W); }
			else { Waypoints.Add(MoveTemp(W)); }
		}
		break;
	case 1: // untrackWaypoint: waypoints.remove(waypoint.id())
		{
			const int32 Existing = MC_FindWaypointIndex(Waypoints, W);
			if (Existing != INDEX_NONE) { Waypoints.RemoveAt(Existing); }
		}
		break;
	default: // updateWaypoint: existing.update(other) — payload copied only if same type class; icon/identifier are final (TrackedWaypoint.java)
		{
			const int32 Existing = MC_FindWaypointIndex(Waypoints, W);
			if (Existing != INDEX_NONE && Waypoints[Existing].Type == W.Type)
			{
				FMCWaypoint& T = Waypoints[Existing];
				switch (W.Type)
				{
				case 0: break;                                  // EmptyWaypoint.update: no-op
				case 1: T.X = W.X; T.Y = W.Y; T.Z = W.Z; break;
				case 2: T.ChunkX = W.ChunkX; T.ChunkZ = W.ChunkZ; break;
				default: T.Azimuth = W.Azimuth; break;
				}
			}
		}
		break;
	}
}

// WaypointStyleManager.get(id) = getOrDefault(id, MISSING) (WaypointStyleManager.java:31-33). Built-ins from the
// vanilla assets/minecraft/waypoint_style JSONs; Styles holds any pack-provided overrides.
const FMCWaypointStyle& FMCWaypoints::GetStyle(const FString& Key) const
{
	for (const FMCWaypointStyle& S : Styles)
	{
		if (S.Key == Key) { return S; }
	}
	if (Key == TEXT("minecraft:default"))
	{
		// default.json: sprites minecraft:default_0..3; near/far default to 128/332 (WaypointStyle.java:17-18); locations get the "hud/locator_bar_dot/" prefix (WaypointStyle.java:29-31).
		static const FMCWaypointStyle Default = [] {
			FMCWaypointStyle S;
			S.Key = TEXT("minecraft:default");
			S.Sprites = {
				TEXT("hud/locator_bar_dot/default_0"), TEXT("hud/locator_bar_dot/default_1"),
				TEXT("hud/locator_bar_dot/default_2"), TEXT("hud/locator_bar_dot/default_3")
			};
			return S;
		}();
		return Default;
	}
	if (Key == TEXT("minecraft:bowtie"))
	{
		// bowtie.json: near_distance 64, sprites minecraft:bowtie + default_0..3.
		static const FMCWaypointStyle Bowtie = [] {
			FMCWaypointStyle S;
			S.Key = TEXT("minecraft:bowtie");
			S.NearDistance = 64;
			S.Sprites = {
				TEXT("hud/locator_bar_dot/bowtie"), TEXT("hud/locator_bar_dot/default_0"), TEXT("hud/locator_bar_dot/default_1"),
				TEXT("hud/locator_bar_dot/default_2"), TEXT("hud/locator_bar_dot/default_3")
			};
			return S;
		}();
		return Bowtie;
	}
	// WaypointStyleManager.java:22
	static const FMCWaypointStyle Missing = [] {
		FMCWaypointStyle S;
		S.NearDistance = 0;
		S.FarDistance = 1;
		S.Sprites = { TEXT("hud/locator_bar_dot/missingno") };
		return S;
	}();
	return Missing;
}

void MCContextBar_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCContextInput& In, const FMCWaypoints& W)
{
	// Hud.java:1297-1311 nextContextualInfoState.
	const bool bCanShowLocator = W.HasWaypoints();          // canShowLocatorInfo = getWaypointManager().hasWaypoints() (:1298)
	const bool bCanShowJump = In.bRidingJumpable;           // canShowVehicleJumpInfo = player.jumpableVehicle() != null (:1299)
	const bool bCanShowXp = In.bHasExperience;              // canShowExperienceInfo = gameMode.hasExperience() (:1300)
	const bool bWillPrioritizeJump = In.JumpRidingScale > 0.0F || (In.bRidingJumpable ? In.JumpCooldown : 0) > 0; // willPrioritizeJumpInfo (Hud.java:1292-1295): scale > 0 || Optionull.mapOrDefault(jumpableVehicle, getJumpCooldown, 0) > 0 — null vehicle reads cooldown as 0
	const bool bWillPrioritizeXp = In.XpDisplayStartTick + 100 > In.TickCount;         // willPrioritizeExperienceInfo (Hud.java:1288-1290), int32 wrap like Java
	int32 State; // Hud.ContextualInfo: 0 EMPTY, 1 EXPERIENCE, 2 LOCATOR, 3 JUMPABLE_VEHICLE (Hud.java:1314-1319)
	if (bCanShowLocator)
	{
		if (bCanShowJump && bWillPrioritizeJump) { State = 3; }                                  // (:1302-1303)
		else { State = (bCanShowXp && bWillPrioritizeXp) ? 1 : 2; }                              // (:1305)
	}
	else if (bCanShowJump) { State = 3; }                                                        // (:1307)
	else { State = bCanShowXp ? 1 : 0; }                                                         // (:1309)

	const int32 Left = (GuiW - 182) / 2;  // ContextualBar.left = (guiScaledWidth - 182) / 2, WIDTH = 182 (ContextualBar.java:12, 22-24)
	const int32 Top = GuiH - 24 - 5;      // ContextualBar.top = guiScaledHeight - 24 - 5, MARGIN_BOTTOM = 24, HEIGHT = 5 (ContextualBar.java:13-14, 26-28)

	// Hud.java:539: the selected bar's extractBackground.
	switch (State)
	{
	case 1: // ExperienceBar.extractBackground (ExperienceBar.java:23-34): background only when xpNeededForNextLevel > 0
		{
			const int32 XpNeeded = MC_XpNeededForNextLevel(In.XpLevel);
			if (XpNeeded > 0)
			{
				const int32 Progress = (int32)(In.XpProgress * 183.0F); // (int)(player.experienceProgress * 183.0F), float multiply then truncate (ExperienceBar.java:27)
				L.Sprite(TEXT("hud/experience_bar_background"), Left, Top, 182, 5);
				if (Progress > 0) { L.SpriteRegion(TEXT("hud/experience_bar_progress"), 182, 5, 0, 0, Left, Top, Progress, 5); }
			}
		}
		break;
	case 3: // JumpableVehicleBar.extractBackground (JumpableVehicleBar.java:28-41): background always, then cooldown or progress
		{
			L.Sprite(TEXT("hud/jump_bar_background"), Left, Top, 182, 5);
			if (In.JumpCooldown > 0) { L.Sprite(TEXT("hud/jump_bar_cooldown"), Left, Top, 182, 5); }
			else
			{
				// Mth.lerpDiscrete(jumpRidingScale, 0, 182) = 0 + floor(alpha * 181) + (alpha > 0 ? 1 : 0) (Mth.java:535-538)
				const int32 Progress = FMath::FloorToInt(In.JumpRidingScale * 181.0F) + (In.JumpRidingScale > 0.0F ? 1 : 0);
				if (Progress > 0) { L.SpriteRegion(TEXT("hud/jump_bar_progress"), 182, 5, 0, 0, Left, Top, Progress, 5); }
			}
		}
		break;
	case 2: // LocatorBar.extractBackground (LocatorBar.java:31-34)
		L.Sprite(TEXT("hud/locator_bar_background"), Left, Top, 182, 5);
		break;
	default: break; // EMPTY bar draws nothing (ContextualBar.EMPTY)
	}

	// Hud.java:540-542: XP level text when the game has experience and experienceLevel > 0.
	if (In.bHasExperience && In.XpLevel > 0)
	{
		// ContextualBar.extractExperienceLevel (ContextualBar.java:30-40): Component.translatable("gui.experience.level", level) as a component tag.
		FNbtTag Tag;
		Tag.Type = ENbtType::Compound;
		FNbtTag KeyTag;
		KeyTag.Type = ENbtType::String;
		KeyTag.Str = TEXT("gui.experience.level");
		Tag.Compound.Add(TEXT("translate"), MakeUnique<FNbtTag>(MoveTemp(KeyTag)));
		FNbtTag With;
		With.Type = ENbtType::List;
		With.ListElementType.Add(ENbtType::Int);
		FNbtTag LevelArg;
		LevelArg.Type = ENbtType::Int;
		LevelArg.I = In.XpLevel;
		With.List.Add(MakeUnique<FNbtTag>(MoveTemp(LevelArg)));
		Tag.Compound.Add(TEXT("with"), MakeUnique<FNbtTag>(MoveTemp(With)));
		const FMCRichText Str = MCRichText_FromNbt(Tag, [](const FString& Key, const FString&) { return MCLang(*Key); });

		const int32 X = (GuiW - L.WidthOf(Str)) / 2; // x = (graphics.guiWidth() - font.width(str)) / 2 (ContextualBar.java:32)
		const int32 Y = GuiH - 24 - 9 - 2;           // y = graphics.guiHeight() - 24 - 9 - 2 (:33)
		L.String(Str, X + 1, Y, -16777216, false);   // 0xFF000000 opaque black shadow pass, shadow = false (:34-37)
		L.String(Str, X - 1, Y, -16777216, false);
		L.String(Str, X, Y + 1, -16777216, false);
		L.String(Str, X, Y - 1, -16777216, false);
		L.String(Str, X, Y, -8323296, false);        // 0xFF80FF20 green fill (:38)
	}

	// Hud.java:543: the selected bar's extractRenderState — only LocatorBar draws anything (LocatorBar.java:36-84).
	if (State == 2 && In.bHasCameraEntity)
	{
		// forEachWaypoint: sorted by distanceSquared reversed, stable so ties keep insertion order (ClientWaypointManager.java:33-38).
		TArray<TPair<double, int32>> Order;
		Order.Reserve(W.Waypoints.Num());
		for (int32 i = 0; i < W.Waypoints.Num(); ++i)
		{
			Order.Add(TPair<double, int32>(MC_DistanceSquared(W.Waypoints[i], In), i));
		}
		Order.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key > B.Key || (A.Key == B.Key && A.Value < B.Value); });

		for (const TPair<double, int32>& Pair : Order)
		{
			const FMCWaypoint& Waypoint = W.Waypoints[Pair.Value];
			// LocatorBar.java:45: skip the waypoint whose left id equals the camera entity's UUID.
			if (Waypoint.bIsUuid && Waypoint.Id == In.CameraUuid) { continue; }

			const double Angle = MC_YawAngleToCamera(Waypoint, In);
			// LocatorBar.java:48: !(angle <= -60.0) && !(angle > 60.0), VISIBLE_DEGREE_RANGE = 60 (:20). NaN angle passes both comparisons, as in Java.
			if (Angle <= -60.0 || Angle > 60.0) { continue; }

			const int32 ScreenMiddle = (int32)FMath::CeilToFloat((GuiW - 9) / 2.0F); // Mth.ceil((graphics.guiWidth() - 9) / 2.0F), float division (LocatorBar.java:50, Mth.java:88-90)
			const FMCWaypointStyle& Style = W.GetStyle(Waypoint.Style);              // getWaypointStyles().get(icon.style) (LocatorBar.java:52)
			const float Distance = (float)std::sqrt((double)(float)MC_DistanceSquared(Waypoint, In)); // Mth.sqrt((float)distanceSquared): float cast, promoted to double for Math.sqrt, cast back (LocatorBar.java:53, Mth.java:64-66)
			const FString& Sprite = MC_StyleSprite(Style, Distance);                 // style.sprite(distance) (LocatorBar.java:54)
			int32 Color;
			if (Waypoint.bHasColor) { Color = Waypoint.Color; }                      // icon.color (LocatorBar.java:54)
			else                                                             // orElseGet: ARGB.setBrightness(ARGB.color(255, hash), 0.9F) (LocatorBar.java:55-57)
			{
				const int32 Hash = Waypoint.bIsUuid ? MC_UuidHash(Waypoint.Id) : MC_StringHash(Waypoint.Name);
				Color = MC_SetBrightness(MC_ColorFromHash(Hash), 0.9F);
			}
			const double DotAngle = Angle * 173.0 / 2.0 / 60.0; // Mth.floor(angle * 173.0 / 2.0 / 60.0), double math (LocatorBar.java:58)
			const int32 DotPosition = FMath::IsNaN(DotAngle) ? 0 : (int32)FMath::Floor(DotAngle); // Mth.floor(double) = (int)Math.floor; (int)NaN is 0 in Java
			// blitSprite(sprite, screenMiddle + dotPosition, top - 2, 9, 9, color), DOT_SIZE = 9 (LocatorBar.java:19, 59)
			L.Sprite(Sprite, ScreenMiddle + DotPosition, Top - 2, 9, 9, Color);

			const EPitchDir Dir = MC_PitchDirection(Waypoint, In); // waypoint.pitchDirectionToCamera(level, gameRenderer, partialTick) (LocatorBar.java:60)
			if (Dir != EPitchDir::None)
			{
				int32 ArrowTop;
				const TCHAR* Arrow;
				if (Dir == EPitchDir::Down) { ArrowTop = 6; Arrow = TEXT("hud/locator_bar_arrow_down"); } // (:63-65)
				else { ArrowTop = -6; Arrow = TEXT("hud/locator_bar_arrow_up"); }                          // (:67)
				// blitSprite(arrowSprite, screenMiddle + dotPosition + 1, top + arrowTop, 7, 5), ARROW_WIDTH = 7, ARROW_HEIGHT = 5 (LocatorBar.java:21-22, 71)
				L.Sprite(Arrow, ScreenMiddle + DotPosition + 1, Top + ArrowTop, 7, 5);
			}
		}
	}
}