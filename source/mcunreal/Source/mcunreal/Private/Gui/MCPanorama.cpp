#include "Gui/MCPanorama.h"
#include "Misc/FileHelper.h"
#include "Player/MCOptions.h" // GMCOptions — panoramaScrollSpeed read where Panorama.java:26 reads it (no Draw caller passes the factor)

const FMCPanorama* GMCPanorama = nullptr;

// Mth.wrapDegrees(float), Mth.java:206-216: % 360 then fold into -180..180
static float MCPanoWrap(float Angle)
{
	float N = FMath::Fmod(Angle, 360.0f);
	if (N >= 180.0f) N -= 360.0f;
	if (N < -180.0f) N += 360.0f;
	return N;
}

// one vertex after the modelview transform, before projection; W = -Zv is the perspective w (camera looks down -Z)
struct FPanoVert { double Xv = 0, Yv = 0, Zv = 0, W = 0; float U = 0, V = 0; };

// Ry(yaw) then Rx(PI + pitch): CubeMap.java:55-57 rotationX(PI), rotateX(pitch deg), rotateY(yaw deg); Rx(PI)*Rx(p) = Rx(PI+p).
// JOML right-handed: Ry: x' = cos*y... x' = cx*x + sz*z, z' = -sx*x + cz*z; Rx: y' = ca*y - sa*z, z' = sa*y + ca*z
static FPanoVert MCPanoView(double X, double Y, double Z, double CY, double SY, double CA, double SA, float U, float V)
{
	const double X1 = CY * X + SY * Z;
	const double Z1 = -SY * X + CY * Z;
	FPanoVert R;
	R.Xv = X1;
	R.Yv = CA * Y - SA * Z1;
	R.Zv = SA * Y + CA * Z1;
	R.W = -R.Zv;
	R.U = U;
	R.V = V;
	return R;
}

// Sutherland-Hodgman of one triangle against the near plane W >= 0.05 (CubeMap.java:28 PROJECTION_Z_NEAR),
// then perspective divide (Projection.java:71 setPerspective, fov 85 vertical, aspect width/height) and fan out to FMCPanoVert
static void MCPanoEmitTri(TArray<FMCPanoVert>& Out, const FPanoVert P[3], int32 Face, double F, double Aspect, int32 ScrW, int32 ScrH)
{
	const double Near = 0.05; // CubeMap.java:28
	FPanoVert Poly[4];        // a triangle clipped by one plane has at most 4 corners
	int32 N = 0;
	for (int32 E = 0; E < 3; ++E)
	{
		const FPanoVert& A = P[E];
		const FPanoVert& B = P[(E + 1) % 3];
		const double DA = A.W - Near, DB = B.W - Near;
		if (DA >= 0) Poly[N++] = A;
		if ((DA >= 0) != (DB >= 0))
		{
			const double T = DA / (DA - DB);
			FPanoVert M;
			M.Xv = A.Xv + T * (B.Xv - A.Xv);
			M.Yv = A.Yv + T * (B.Yv - A.Yv);
			M.Zv = A.Zv + T * (B.Zv - A.Zv);
			M.W = A.W + T * (B.W - A.W);
			M.U = A.U + T * (B.U - A.U);
			M.V = A.V + T * (B.V - A.V);
			Poly[N++] = M;
		}
	}
	if (N < 3) return;
	double SX[4], SY[4];
	float UU[4], VV[4];
	for (int32 K = 0; K < N; ++K)
	{
		SX[K] = ((F / Aspect) * Poly[K].Xv / Poly[K].W * 0.5 + 0.5) * (double)ScrW;            // ndc x = clipX / w, clipX = (fov/aspect) * x
		SY[K] = (0.5 - F * Poly[K].Yv / (2.0 * Poly[K].W)) * (double)ScrH;                     // GUI y grows downwards
		UU[K] = Poly[K].U;
		VV[K] = Poly[K].V;
	}
	for (int32 K = 1; K + 1 < N; ++K)
	{
		for (int32 C = 0; C < 3; ++C)
		{
			const int32 Src = C == 0 ? 0 : K + C - 1; // fan (0, K, K+1)
			FMCPanoVert V;
			V.X = SX[Src];
			V.Y = SY[Src];
			V.U = UU[Src];
			V.V = VV[Src];
			V.Face = Face;
			Out.Add(V);
		}
	}
}

// the six cube quads in CubeMap.java:76-99 vertex order. Face index = panorama file: +Z = panorama_0 (front at yaw 0),
// +X = _1, -Z = _2, -X = _3, -Y = _4 (screen top), +Y = _5 (screen bottom), from CubemapTextureProvider.java:18
// SUFFIXES {_1,_3,_5,_4,_0,_2} laid out in GL cube layer order (+X,-X,+Y,-Y,+Z,-Z).
static const double MCPanoQuads[6][4][3] = {
	{ { -1, -1, 1 }, { -1, 1, 1 }, { 1, 1, 1 }, { 1, -1, 1 } },   // +Z, CubeMap.java:76-79
	{ { 1, -1, 1 }, { 1, 1, 1 }, { 1, 1, -1 }, { 1, -1, -1 } },   // +X, CubeMap.java:80-83
	{ { 1, -1, -1 }, { 1, 1, -1 }, { -1, 1, -1 }, { -1, -1, -1 } }, // -Z, CubeMap.java:84-87
	{ { -1, -1, -1 }, { -1, 1, -1 }, { -1, 1, 1 }, { -1, -1, 1 } },  // -X, CubeMap.java:88-91
	{ { -1, -1, -1 }, { -1, -1, 1 }, { 1, -1, 1 }, { 1, -1, -1 } },  // -Y, CubeMap.java:92-95
	{ { -1, 1, 1 }, { -1, 1, -1 }, { 1, 1, -1 }, { 1, 1, 1 } }       // +Y, CubeMap.java:96-99
};

bool FMCPanorama::Load(const FString& InDir)
{
	Dir = InDir;
	for (int32 I = 0; I < 6; ++I)
	{
		const FString Path = Dir / FString::Printf(TEXT("panorama_%d.png"), I); // Panorama base "textures/gui/title/background/panorama" + SUFFIXES (GuiRenderer.java:85, CubemapTextureProvider.java:18)
		TArray<uint8> Png;
		if (!FFileHelper::LoadFileToArray(Png, *Path) || Png.Num() < 24) return false; // missing file (card)
		static const uint8 Sig[8] = { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A };
		for (int32 K = 0; K < 8; ++K) { if (Png[K] != Sig[K]) return false; }
		if (Png[12] != 'I' || Png[13] != 'H' || Png[14] != 'D' || Png[15] != 'R') return false;
		const int32 PW = (int32)(((uint32)Png[16] << 24) | ((uint32)Png[17] << 16) | ((uint32)Png[18] << 8) | (uint32)Png[19]); // IHDR width, big endian
		const int32 PH = (int32)(((uint32)Png[20] << 24) | ((uint32)Png[21] << 16) | ((uint32)Png[22] << 8) | (uint32)Png[23]); // IHDR height
		if (PW < 16 || PH < 16) return false; // smaller than 16 pixels (card)
	}
	return true;
}

void FMCPanorama::Draw(FMCGuiList& L, int32 W, int32 H, float SpinDelta)
{
	// SpinDelta = getRealtimeDeltaTicks() (Panorama.java:25); Panorama.java:26-28: delta = a * optionsRenderState.panoramaSpeed,
	// spin = wrapDegrees(spin + delta * 0.1F). The option is read here because no caller pre-multiplies it (Panorama.java:26).
	const float PanoSpeed = (float)GMCOptions.Get(TEXT("panoramaScrollSpeed")); // Options.java:319-326 panoramaSpeed, default 1.0
	Spin = MCPanoWrap(Spin + SpinDelta * PanoSpeed * 0.1F); // Panorama.java:27-28
	const double Yaw = (double)-Spin * UE_DOUBLE_PI / 180.0;               // Panorama.java:31 renders -spin; CubeMap.java:57 rotateY(degrees * PI/180)
	const double A = UE_DOUBLE_PI + 10.0 * UE_DOUBLE_PI / 180.0;            // CubeMap.java:55-56 rotationX(PI) then rotateX(pitch); pitch 10 from GuiRenderer.java:114 cubeMap.render(10.0F, spin)
	const double CY = FMath::Cos(Yaw), SY = FMath::Sin(Yaw), CA = FMath::Cos(A), SA = FMath::Sin(A);
	const double F = 1.0 / FMath::Tan(85.0 * UE_DOUBLE_PI / 360.0);         // CubeMap.java:30 PROJECTION_FOV = 85, vertical (Projection.java:71 setPerspective(fov, width/height, ...))
	const double Aspect = H > 0 ? (double)W / (double)H : 1.0;              // Projection.java:71 width / height
	const double Step = 1.0 / 32.0;                                         // 32 x 32 grid per face (card)

	Verts.Reset();
	Verts.Reserve(6 * 32 * 32 * 6);
	for (int32 Face = 0; Face < 6; ++Face)
	{
		const double(*Q)[3] = MCPanoQuads[Face];
		// grid point (a, b) = c0 + a * (c3 - c0) + b * (c1 - c0); U = a, V = b on every face: the GL cube lookup
		// by position, with the pictures mirrored vertically at load (CubemapTextureProvider.java:21, copyRect mirrorY = true)
		const double Ax = Q[3][0] - Q[0][0], Ay = Q[3][1] - Q[0][1], Az = Q[3][2] - Q[0][2];
		const double Bx = Q[1][0] - Q[0][0], By = Q[1][1] - Q[0][1], Bz = Q[1][2] - Q[0][2];
		for (int32 J = 0; J < 32; ++J)
		{
			for (int32 I = 0; I < 32; ++I)
			{
				const double A0 = I * Step, A1 = (I + 1) * Step, B0 = J * Step, B1 = (J + 1) * Step;
				const double GA[4][2] = { { A0, B0 }, { A1, B0 }, { A1, B1 }, { A0, B1 } }; // cell corners (a, b), two triangles below
				static const int32 Idx[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } }; // triangle 0: (00, 10, 11), triangle 1: (00, 11, 01)
				for (int32 T = 0; T < 2; ++T)
				{
					FPanoVert P[3];
					for (int32 C = 0; C < 3; ++C)
					{
						const double Pa = GA[Idx[T][C]][0], Pb = GA[Idx[T][C]][1];
						const double X = Q[0][0] + Pa * Ax + Pb * Bx;
						const double Y = Q[0][1] + Pa * Ay + Pb * By;
						const double Z = Q[0][2] + Pa * Az + Pb * Bz;
						P[C] = MCPanoView(X, Y, Z, CY, SY, CA, SA, (float)Pa, (float)Pb);
					}
					MCPanoEmitTri(Verts, P, Face, F, Aspect, W, H);
				}
			}
		}
	}
	// the overlay picture goes over the cube (GuiRenderer.java:113-115 draws the cube first, then the GUI; Panorama.java:32
	// blit(PANORAMA_OVERLAY, 0, 0, 0, 0, width, height, texW 16, texH 128))
	L.Add(FMCGuiOp::EKind::Panorama, 0, 0, W, H, -1); GMCPanorama = this;
	L.Texture(TEXT("textures/gui/title/background/panorama_overlay.png"), 0, 0, 0, 0, W, H, 16, 128); // Panorama.java:11,32
	L.Ops.Last().UW = 16; L.Ops.Last().VH = 128; // the whole 16 x 128 picture stretched over the screen (srcWidth, srcHeight)
}

void MCPanorama_Draw(FMCGuiList& L, int32 W, int32 H)
{
	static FMCPanorama Pano; static double Before = 0; const double Now = FPlatformTime::Seconds(); const float Ticks = Before > 0 ? (float)FMath::Min(20.0, (Now - Before) * 20.0) : 0.0f; Before = Now; Pano.Draw(L, W, H, Ticks);
}
