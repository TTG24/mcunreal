// MCTerrainGpu.cpp: see MCTerrainGpu.h.
#include "MCTerrainGpu.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "MCPlain.h"
#include "MCMem.h"
#include "Misc/ConfigCacheIni.h"
#include "MCLitVoxel.h"
#include "MCUltra.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "Engine/Engine.h"
#include "GlobalShader.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"
#include "MeshDrawShaderBindings.h"
#include "MeshMaterialShader.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "RenderingThread.h"
#include "Modules/ModuleManager.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveUniformShaderParameters.h"
#include "RenderGraphUtils.h"
#include "RHIResourceUtils.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "PostProcess/PostProcessInputs.h"
#include "SceneTextures.h"
#include "RenderTargetPool.h"
#include "RHIGPUReadback.h"
#include "HAL/IConsoleManager.h"
#include "ShaderCore.h"
#include "FXRenderingUtils.h"
#include "ShaderParameterUtils.h"
#include "HAL/FileManager.h"
#include "SpanAllocator.h"

DEFINE_LOG_CATEGORY_STATIC(LogMCTerrain, Log, All);

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <dxgi1_4.h>
#include "Windows/HideWindowsPlatformTypes.h"
#include "Microsoft/COMPointer.h"
static TComPtr<IDXGIAdapter3> Card; // let go before the program ends (MCTerrain_Release): released while the DLL is unloaded, it raised an exception and the program hung
static void ReleaseCard() { Card.Reset(); }
FMCVideoMemory MCVideoMemory() // Windows counts for the whole program, whether it draws with DirectX or Vulkan
{
	static bool bLooked = false; static FMCVideoMemory M; static double Next = 0.0; const double Now = FPlatformTime::Seconds(); if (Now < Next) return M; Next = Now + 0.5;
	if (!bLooked)
	{
		bLooked = true; TComPtr<IDXGIFactory1> F;
		if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&F)))
		{
			TComPtr<IDXGIAdapter1> A; for (UINT i = 0; A.Reset(), F->EnumAdapters1(i, &A) == S_OK; ++i)
			{
				DXGI_ADAPTER_DESC1 D; if (FAILED(A->GetDesc1(&D)) || D.VendorId != (UINT)GRHIVendorId || D.DeviceId != (UINT)GRHIDeviceId || (int64)D.DedicatedVideoMemory <= M.Total) continue;
				TComPtr<IDXGIAdapter3> T; if (SUCCEEDED(A->QueryInterface(__uuidof(IDXGIAdapter3), (void**)&T))) { Card = T; M.Total = (int64)D.DedicatedVideoMemory; }
			}
		}
	}
	DXGI_QUERY_VIDEO_MEMORY_INFO I; if (Card && SUCCEEDED(Card->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &I))) { M.Used = (int64)I.CurrentUsage; M.Budget = (int64)I.Budget; }
	return M;
}
#else
static void ReleaseCard() {}
FMCVideoMemory MCVideoMemory() { return {}; }
#endif

static void MCTerrain_Release();
class FMCTerrainGpuModule : public IModuleInterface
{
	// The engine would send crash reports and usage data of its crash program to Epic Games; both are on by default, and a game run cannot even read the player's own choice (GEditorSettingsIni is empty then, so the
	// defaults hold). Here it gets a settings file that exists only in memory and says no. With the window off as well the crash program is never asked: nothing is shown and nothing leaves this computer.
	// The log holds the error and the call stack. Early enough: Check: dev/tests/nosend1.py.
	static void KeepToOurselves()
	{
		if (!GConfig || (GIsEditor && !IsRunningGame())) return;
		const auto Off = [] // where the crash handler of the engine looks
		{
			if (GEditorSettingsIni.IsEmpty() || !GConfig->Find(GEditorSettingsIni)) { GEditorSettingsIni = TEXT("MCUnrealPrivacy.ini"); if (!GConfig->Find(GEditorSettingsIni)) GConfig->Add(GEditorSettingsIni, FConfigFile()); } // a name without .ini is only looked for among the files the engine knows
			if (FConfigFile* F = GConfig->Find(GEditorSettingsIni)) F->NoSave = true; // never written: the player's settings for his other Unreal projects stay as they are
			GConfig->SetBool(TEXT("/Script/UnrealEd.CrashReportsPrivacySettings"), TEXT("bSendUnattendedBugReports"), false, GEditorSettingsIni); GConfig->SetBool(TEXT("/Script/UnrealEd.AnalyticsPrivacySettings"), TEXT("bSendUsageData"), false, GEditorSettingsIni);
		};
		Off();
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("WindowsPlatformCrashContext.ForceCrashReportDialogOff"))) V->Set(true, ECVF_SetByCode);
		FCrashOverrideParameters No; No.bSetCrashReportClientMessageText = false; No.bSetGameNameSuffix = false; No.SendUnattendedBugReports = false; No.SendUsageData = false; FCoreDelegates::CrashOverrideParamsChanged.Broadcast(No); // for the crash program that watches beside the game: it sent a note about every run
		FCoreDelegates::OnPostEngineInit.AddLambda([Off] // read back the way the engine will ask
		{
			Off(); // again: the build without the editor sets up its settings files anew on the way
			bool bA = true, bB = true; GConfig->GetBool(TEXT("/Script/UnrealEd.CrashReportsPrivacySettings"), TEXT("bSendUnattendedBugReports"), bA, GEditorSettingsIni); GConfig->GetBool(TEXT("/Script/UnrealEd.AnalyticsPrivacySettings"), TEXT("bSendUsageData"), bB, GEditorSettingsIni);
			const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("WindowsPlatformCrashContext.ForceCrashReportDialogOff"));
			UE_LOG(LogMCTerrain, Log, TEXT("PRIVACY: crash reports to Epic %s, usage data %s, crash window %s"), bA ? TEXT("ON") : TEXT("off"), bB ? TEXT("ON") : TEXT("off"), V && V->GetBool() ? TEXT("off") : TEXT("ON"));
		});
	}
	// Intel's frame generation takes over the window as soon as its module is loaded So it is always loaded, switched off (r.XeFG.Enabled 0), and the player can switch it on at any time without a new start (asked for on 2026-12-27).
	// It stays out where there is no window (hidden tests)
	// On a card of NVIDIA the frame generation of DLSS does this instead (Plugins/NVIDIA, StreamlineRHI, loaded in the same phase): only one of the two may have the window.
	static void FrameGeneration()
	{
		FCommandLine::Append(TEXT(" -ngxdisableota -slnoota")); // the libraries of NVIDIA never ask the net for newer ones of themselves
		const bool bNvidia = FPlatformMisc::GetPrimaryGPUBrand().Contains(TEXT("NVIDIA")) && FPaths::FileExists(FPaths::ProjectPluginsDir() / TEXT("NVIDIA/StreamlineCore/StreamlineCore.uplugin"));
		FString Options; FFileHelper::LoadFileToString(Options, *(FPaths::ProjectSavedDir() / TEXT("options.txt"))); int32 Frames = 0; const FString Key = TEXT("frameGeneration:");
		if (const int32 At = Options.Find(Key, ESearchCase::CaseSensitive); At != INDEX_NONE) Frames = FCString::Atoi(*Options.Mid(At + Key.Len(), 8));
		const bool bOut = Frames < 0 || (Frames == 0 && FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"))); if (bOut || !bNvidia) FCommandLine::Append(TEXT(" -slno")); if (bNvidia && !bOut) { FCommandLine::Append(TEXT(" -XeFGDisabled -XeLLDisabled")); return; }
		if ((Frames < 0 || (Frames == 0 && FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen")))) && !FParse::Param(FCommandLine::Get(), TEXT("XeFGDisabled"))) FCommandLine::Append(TEXT(" -XeFGDisabled -XeLLDisabled")); // XeLL, the latency part, is of use only to frame generation, and loaded without it the first frame crashed (2026-12-27)
	}
	virtual void StartupModule() override { KeepToOurselves(); FrameGeneration(); FCoreDelegates::OnEnginePreExit.AddStatic(&MCTerrain_Release); AddShaderSourceDirectoryMapping(TEXT("/MCTerrain"), FPaths::Combine(FPaths::ProjectDir(), TEXT("Shaders/MCTerrain"))); }
};
IMPLEMENT_MODULE(FMCTerrainGpuModule, MCTerrainGpu);

static constexpr int32 GMCQuads = 64;                          // MC_QUADS_PER_CLUSTER
static constexpr uint32 GMCFaceBytes = sizeof(FMCGpuQuad), GMCPoolVerts = 64u * 1024 * 1024 / GMCFaceBytes; // one memory block: 64 MB of faces, 8 million
static TAutoConsoleVariable<int32> CVarSmall(TEXT("mc.terrain.small"), 0, TEXT("1: new memory blocks for the terrain are 16 MB instead of 64 (preset Potato, Render/MCLook.cpp)"), ECVF_RenderThreadSafe);
static constexpr int32 GMCPoolClusters = 256 * 1024;           // 8 MB
static constexpr int32 GMCMaxVisible = 256 * 1024;

static constexpr int32 GMCShadowLists = 6;                     // so many shadow cascades can be culled in one frame

uint8 MCTerrainGpu_LightColor(const FLinearColor& C) // MCTerrain.ush MCLightColor
{
	const float M = FMath::Max3(C.R, C.G, C.B); if (M <= 0.0f) return 0; const FVector3f R(FMath::Sqrt(C.R / M), FMath::Sqrt(C.G / M), FMath::Sqrt(C.B / M)); const int32 Top = R.X >= R.Y && R.X >= R.Z ? 0 : R.Y >= R.Z ? 1 : 2;
	const float A = Top == 0 ? R.Y : R.X, B = Top == 2 ? R.Y : R.Z; return (uint8)(1 + Top * 42 + FMath::RoundToInt32(A * 5.0f) * 7 + FMath::RoundToInt32(B * 6.0f));
}

FLinearColor MCTerrainGpu_LightHue(uint8 I)
{
	if (I == 0 || I > 126) return FLinearColor(1.0f, 0.62f, 0.32f); --I; const int32 M = I / 42; const float A = FMath::Square((I % 42 / 7) / 5.0f), B = FMath::Square((I % 7) / 6.0f); return M == 0 ? FLinearColor(1, A, B) : M == 1 ? FLinearColor(A, 1, B) : FLinearColor(A, B, 1);
}

// ---- packing, on a worker ----
static int32 MCTerrain_Facing(const FMCGpuSourceVertex* V, FVector3f& N) // one of the six directions only when the whole quad is flat and looks exactly that way; everything else (6) is always drawn
{
	const FVector3f A = V[0].Pos, B = V[1].Pos, C = V[2].Pos, D = V[3].Pos; N = ((B - A) ^ (C - A)).GetSafeNormal(); if (FMath::Abs(N | (D - A)) >= 0.01f) return 6;
	return N.X < -0.9999f ? 0 : N.X > 0.9999f ? 1 : N.Y < -0.9999f ? 2 : N.Y > 0.9999f ? 3 : N.Z < -0.9999f ? 4 : N.Z > 0.9999f ? 5 : 6;
}
static FMCGpuVertex MCTerrain_Vertex(const FMCGpuSourceVertex& S, float BaseY, int32 AtlasW, int32 AtlasH, FVector3f& P)
{
	P = FVector3f(S.Pos.X / 16.0f, (S.Pos.Y - BaseY) / 16.0f, S.Pos.Z / 16.0f); const auto Fix = [](float F) { return (uint32)FMath::Clamp(FMath::RoundToInt32((F + 1.0f) * 2048.0f), 0, 65535); }; FMCGpuVertex G;
	G.PosXY = Fix(P.X) | Fix(P.Y) << 16; G.PosZLight = Fix(P.Z) | (uint32)S.BlockLight << 16 | (uint32)S.SkyLight << 24;
	G.UV = (uint32)FMath::Clamp(FMath::RoundToInt32(S.UV.X * AtlasW * 16.0f), 0, 65535) | (uint32)FMath::Clamp(FMath::RoundToInt32(S.UV.Y * AtlasH * 16.0f), 0, 65535) << 16;
	G.Color = (uint32)S.Color.R | (uint32)S.Color.G << 8 | (uint32)S.Color.B << 16 | (uint32)(S.Color.A < 128 ? S.Color.A : 255 - FMath::Min<int32>(S.LightColor, 127)) << 24 /* 1..127: it hangs (MCHang_At) */; return G;
}
static void MCTerrain_Cluster(FMCGpuCluster& K, int32 ChunkX, int32 ChunkZ, int32 Sec, uint32 Rest, const FVector3f& Lo, const FVector3f& Hi)
{
	const uint32 Y = (uint32)Sec & 0xffff; K.A[0] = ((uint32)ChunkX & 0xffffff) | (Y & 0xff) << 24; K.A[1] = ((uint32)ChunkZ & 0xffffff) | (Y >> 8) << 24; K.A[3] = Rest;
	const auto Byte = [](float F, bool bUp) { return (uint32)FMath::Clamp(bUp ? FMath::CeilToInt32((F + 1.0f) * 8.0f) : FMath::FloorToInt32((F + 1.0f) * 8.0f), 0, 255); };
	K.B[0] = Byte(Lo.X, false) | Byte(Lo.Y, false) << 8 | Byte(Lo.Z, false) << 16; K.B[1] = Byte(Hi.X, true) | Byte(Hi.Y, true) << 8 | Byte(Hi.Z, true) << 16; const float NoFade = -1.0f; FMemory::Memcpy(&K.B[2], &NoFade, 4);
}

// What one looks through has to be drawn from far to near. Two facts make that exact without sorting anything while the eye moves:
//  1. In a grid, a block (or section) can only stand in front of another one if it is not farther from the eye along any axis. So the sum of the three distances, counted in blocks, is a right order from everywhere.
//  2. Seen from a block that lies on one side of a section along every axis, that order is always the same. There are eight such sides: eight orders a section, made here. A section the eye is level with is drawn in up to
//     eight parts, each with the blocks on one side of the eye (MCTerrainVertexFactory.ush); the parts farther away come first.
// Where all faces of a section lie flat (the open sea, ice on it), no order is needed at all: the ones seen from above are drawn from below upwards, the ones seen from below downwards.
TSharedPtr<FMCGpuColumn> MCTerrainGpu_PackClear(int32 ChunkX, int32 ChunkZ, int32 NumVerts, int32 NumWater, TFunctionRef<FMCGpuSourceVertex(int32)> Get, int32 AtlasW, int32 AtlasH)
{ MC_MEM("Faces");
	TSharedPtr<FMCGpuColumn> Out = MakeShared<FMCGpuColumn>(); const int32 Quads = NumVerts / 4, Water = NumWater / 4; if (!Quads) return Out; TArray<FMCGpuSourceVertex> V; V.SetNumUninitialized(Quads * 4); for (int32 i = 0; i < Quads * 4; ++i) V[i] = Get(i);
	struct FQ { int32 Quad, Section; uint8 Facing, X, Y, Z; bool bWater, bInner; float Plane, Out; int32 First; }; TArray<FQ> Q; Q.Reserve(Quads); struct FSec { bool bFlat = true, bWater = false, bGlass = false; }; TMap<int32, FSec> Secs;
	for (int32 q = 0; q < Quads; ++q)
	{
		const FMCGpuSourceVertex* W = &V[q * 4]; FVector3f N; FQ O; O.Quad = q; O.Facing = (uint8)MCTerrain_Facing(W, N); O.bWater = q < Water; const FVector3f Mid = (W[0].Pos + W[2].Pos) * 0.5f, In = Mid - N * 0.16f; O.Section = FMath::FloorToInt32(In.Y / 256.0f);
		const FVector3f L((In.X) / 16.0f, (In.Y - O.Section * 256.0f) / 16.0f, In.Z / 16.0f); O.X = (uint8)FMath::Clamp(FMath::FloorToInt32(L.X), 0, 15); O.Y = (uint8)FMath::Clamp(FMath::FloorToInt32(L.Y), 0, 15); O.Z = (uint8)FMath::Clamp(FMath::FloorToInt32(L.Z), 0, 15);
		O.Out = (Mid - FVector3f(O.X * 16.0f + 8.0f, O.Section * 256.0f + O.Y * 16.0f + 8.0f, O.Z * 16.0f + 8.0f)) | N; O.bInner = O.Facing == 6 || O.Out < 7.99f; O.Plane = Mid.Y; O.First = 0;
		FSec& S = Secs.FindOrAdd(O.Section); S.bFlat &= O.Facing == 2 || O.Facing == 3; (O.bWater ? S.bWater : S.bGlass) = true; Q.Add(O);
	}
	// The faces themselves: water, then glass; in each of them by section and direction. In a flat section the lowest first if they look up, the highest first if they look down.
	Q.StableSort([](const FQ& A, const FQ& B) { if (A.bWater != B.bWater) return A.bWater; if (A.Section != B.Section) return A.Section < B.Section; if (A.Facing != B.Facing) return A.Facing < B.Facing; return A.Facing == 2 ? A.Plane > B.Plane : A.Facing == 3 ? A.Plane < B.Plane : false; });
	Out->Quads.Reserve(Quads * 3); Out->Half = MCFaces::Now(); FMCGpuVertex Four[4]; TMap<int32, int32> Next; // the next place in the order of a section
	const auto SeqOf = [&Q, &V](int32 Sec, const FQ& O) { int32 S = 0; TArray<float, TInlineAllocator<16>> P; for (const FQ& B : Q) if (B.Section == Sec) { if (O.Facing == 3 && B.Facing == 2) P.AddUnique(-1e6f - B.Plane); else if (B.Facing == O.Facing && (O.Facing == 2 ? B.Plane > O.Plane : B.Plane < O.Plane)) P.AddUnique(B.Plane); } S = P.Num(); return S; }; // flat sections with water and glass: planes that come before this one
	for (int32 At = 0; At < Quads;)
	{
		const FQ& O = Q[At]; const FSec S = Secs[O.Section]; const bool bPlanes = S.bFlat && S.bWater && S.bGlass; int32 End = At + 1;
		while (End < Quads && End - At < GMCQuads && Q[End].bWater == O.bWater && Q[End].Section == O.Section && Q[End].Facing == O.Facing && (!bPlanes || Q[End].Plane == O.Plane)) ++End;
		FVector3f Lo(1e9f), Hi(-1e9f), P; FMCGpuCluster K; K.A[2] = Out->Quads.Num();
		for (int32 i = At; i < End; ++i) { Q[i].First = Out->Quads.Num(); for (int32 k = 0; k < 4; ++k) { Four[k] = MCTerrain_Vertex(V[Q[i].Quad * 4 + k], Q[i].Section * 256.0f, AtlasW, AtlasH, P); Lo = FVector3f::Min(Lo, P); Hi = FVector3f::Max(Hi, P); } Out->Quads.Add(MCFaces::Pack(Four, Out->Half)); }
		MCTerrain_Cluster(K, ChunkX, ChunkZ, O.Section, (uint32)(End - At) | (uint32)O.Facing << 8 | (S.bFlat ? 0u : 1u << 20) | (O.bWater ? 1u << 21 : 1u << 22), Lo, Hi); K.B[3] = !S.bFlat ? 0 : bPlanes ? (uint32)SeqOf(O.Section, O) : (uint32)Next.FindOrAdd(O.Section)++;
		Out->Clusters.Add(K); (O.bWater ? Out->WaterQuads : Out->GlassQuads) += End - At; ++(O.bWater ? Out->WaterClusters : Out->GlassClusters); At = End;
	}
	// The orders. Bit a of Side: the blocks on the lower side of the eye along axis a; the farthest parts (most of these bits) first.
	static const uint8 Sides[8] = { 7, 6, 5, 3, 4, 2, 1, 0 }; TArray<const FQ*> L; struct FKey { int32 Far; float Out; const FQ* Q; }; TArray<FKey> Keys;
	for (const auto& Sp : Secs) if (!Sp.Value.bFlat)
	{
		L.Reset(); for (const FQ& O : Q) if (O.Section == Sp.Key) L.Add(&O); uint32 Seq = 0;
		for (const uint8 Side : Sides)
		{
			Keys.Reset(); for (const FQ* O : L)
			{
				if (O->Facing < 6) { const int32 Ax = O->Facing >> 1; const bool bUp = O->Facing & 1, bLow = Side >> Ax & 1; if (bLow ? !bUp : bUp && !O->bInner) continue; } // looks away from every eye this order is for
				Keys.Add({ (Side & 1 ? 15 - O->X : O->X) + (Side & 2 ? 15 - O->Y : O->Y) + (Side & 4 ? 15 - O->Z : O->Z), O->Out, O });
			}
			Keys.StableSort([](const FKey& A, const FKey& B) { return A.Far != B.Far ? A.Far > B.Far : A.Out < B.Out; }); // in one block: what lies inside before what lies around it (slime, honey)
			for (int32 At = 0; At < Keys.Num(); At += GMCQuads)
			{
				const int32 Num = FMath::Min(GMCQuads, Keys.Num() - At); FMCGpuCluster K; FVector3f Lo(1e9f), Hi(-1e9f); K.A[2] = Out->Quads.Num(); uint32 Has = 0; uint32 Words[GMCQuads] = {};
				for (int32 i = 0; i < Num; ++i)
				{
					const FQ& O = *Keys[At + i].Q; Has |= O.bWater ? 1u << 21 : 1u << 22; Words[i] = FMath::Min<uint32>(K.A[2] - O.First, 0x7ffff) | ((uint32)O.X | (uint32)O.Y << 4 | (uint32)O.Z << 8) << 19 | (O.bWater ? 1u << 31 : 0u);
					for (int32 k = 0; k < 4; ++k) { const FVector3f& S = V[O.Quad * 4 + k].Pos; const FVector3f P(S.X / 16.0f, S.Y / 16.0f - Sp.Key * 16.0f, S.Z / 16.0f); Lo = FVector3f::Min(Lo, P); Hi = FVector3f::Max(Hi, P); }
				}
				for (int32 i = 0; i < Num; i += 2) Out->Quads.Add({ Words[i], i + 1 < Num ? Words[i + 1] : 0u }); // two numbers in the place of a face: a face is reached by counting back from the start of the list
				MCTerrain_Cluster(K, ChunkX, ChunkZ, Sp.Key, (uint32)Num | 6u << 8 | 1u << 16 | (uint32)Side << 17 | Has, Lo, Hi); K.B[3] = Seq++; Out->Clusters.Add(K);
			}
		}
	}
	return Out;
}

// Test: mc.test.clearorder ROUNDS. Random blocks of see-through kinds in a few sections, an eye somewhere, the drawing order as MCTerrainSort.usf and MCTerrainVertexFactory.ush make it, and rays: on every ray each face must come after all faces behind it.
static FAutoConsoleCommand GMCTestClearOrder(TEXT("mc.test.clearorder"), TEXT("checks the order in which water and glass are drawn"), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
{
	FRandomStream Rnd(4711); const int32 Rounds = Args.Num() ? FCString::Atoi(*Args[0]) : 40; int64 Hits = 0, Wrong = 0, Lost = 0; constexpr int32 N = 2, H = 2; // chunks each way, sections
	for (int32 Round = 0; Round < Rounds; ++Round)
	{
		const float Fill = Rnd.FRandRange(0.02f, 0.5f); const bool bSea = Round % 4 == 3; TArray<uint8> Kind; Kind.SetNumZeroed(N * 16 * N * 16 * H * 16); const auto At = [&](int32 X, int32 Y, int32 Z) -> uint8 { return X < 0 || Y < 0 || Z < 0 || X >= N * 16 || Z >= N * 16 || Y >= H * 16 ? 0 : Kind[(Y * N * 16 + Z) * N * 16 + X]; };
		for (int32 Y = 0; Y < H * 16; ++Y) for (int32 Z = 0; Z < N * 16; ++Z) for (int32 X = 0; X < N * 16; ++X) Kind[(Y * N * 16 + Z) * N * 16 + X] = bSea ? (Y < 14 ? 1 : Y == 14 ? (Rnd.FRand() < 0.5f ? 2 : 1) : 0) : Rnd.FRand() < Fill ? (uint8)Rnd.RandRange(1, 3) : 0; // 1 water, 2 ice, 3 slime (a box in a box)
		struct FFace { FVector3f P[4], N; }; TArray<FFace> Draw; struct FInst { int32 Key; TArray<FFace> F; }; TArray<FInst> Inst; const FVector3f Eye(Rnd.FRandRange(-20.0f, N * 16 + 20.0f), Rnd.FRandRange(-20.0f, H * 16 + 20.0f), Rnd.FRandRange(-20.0f, N * 16 + 20.0f)); const FIntVector Cell(FMath::FloorToInt32(Eye.X), FMath::FloorToInt32(Eye.Y), FMath::FloorToInt32(Eye.Z)); int64 Made = 0, Seen = 0;
		for (int32 Cz = 0; Cz < N; ++Cz) for (int32 Cx = 0; Cx < N; ++Cx)
		{
			TArray<FMCGpuSourceVertex> V[2]; const auto Box = [&](int32 X, int32 Y, int32 Z, float Lo, float Hi, float Top, uint8 K, bool bAll) { static const int32 Dir[6][3] = { { -1, 0, 0 }, { 1, 0, 0 }, { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 } }; for (int32 d = 0; d < 6; ++d)
			{
				if (!bAll && At(Cx * 16 + X + Dir[d][0], Y + Dir[d][1], Cz * 16 + Z + Dir[d][2]) == K) continue; const int32 a = d >> 1, b = (a + 1) % 3, e = (a + 2) % 3; const float L[3] = { X + Lo, Y + Lo, Z + Lo }, G[3] = { X + Hi, Y + Top, Z + Hi }; for (int32 Side = 0; Side < (K == 1 ? 2 : 1); ++Side) for (int32 k = 0; k < 4; ++k)
				{
					const int32 q = ((d & 1) != Side) ? k : 3 - k; float P[3]; P[a] = d & 1 ? G[a] : L[a]; P[b] = q == 1 || q == 2 ? G[b] : L[b]; P[e] = q >= 2 ? G[e] : L[e]; FMCGpuSourceVertex S{}; S.Pos = FVector3f(P[0], P[1], P[2]) * 16.0f; S.Color = FColor::White; V[K == 1 ? 0 : 1].Add(S);
				}
			} };
			for (int32 Y = 0; Y < H * 16; ++Y) for (int32 Z = 0; Z < 16; ++Z) for (int32 X = 0; X < 16; ++X) if (const uint8 K = At(Cx * 16 + X, Y, Cz * 16 + Z)) { if (K == 1) Box(X, Y, Z, 0.002f, 0.998f, At(Cx * 16 + X, Y + 1, Cz * 16 + Z) == 1 ? 1.0f : 0.888f, 1, false); else Box(X, Y, Z, 0.0f, 1.0f, 1.0f, K, false); if (K == 3) Box(X, Y, Z, 0.1875f, 0.8125f, 0.8125f, 3, true); }
			const TSharedPtr<FMCGpuColumn> C = MCTerrainGpu_PackClear(Cx, Cz, V[0].Num() + V[1].Num(), V[0].Num(), [&](int32 i) { return i < V[0].Num() ? V[0][i] : V[1][i - V[0].Num()]; }, 16, 16);
			for (const FMCGpuCluster& K : C->Clusters)
			{
				const uint32 Flags = K.A[3] >> 16, Num = K.A[3] & 0xff; const int32 Sec = (int32)(int16)(uint16)((K.A[0] >> 24) | (K.A[1] >> 24) << 8); const FIntVector S(Cx, Sec, Cz), L = Cell - S * 16; if (!(Flags & 1) && (Flags & 16)) continue; bool bOut = false; if (Flags & 1) for (int32 a = 0; a < 3; ++a) bOut |= Flags >> (a + 1) & 1 ? L[a] <= 0 : L[a] > 15; if (bOut) continue;
				const FIntVector Es(FMath::FloorToInt32(Eye.X / 16), FMath::FloorToInt32(Eye.Y / 16), FMath::FloorToInt32(Eye.Z / 16)); const int32 D = FMath::Abs(S.X - Es.X) + FMath::Abs(S.Y - Es.Y) + FMath::Abs(S.Z - Es.Z); FInst& I = Inst.AddDefaulted_GetRef(); I.Key = (31 - D) * 2048 + (int32)K.B[3];
				for (uint32 q = 0; q < Num; ++q)
				{
					uint32 First = K.A[2] + q; if (Flags & 1) { const FMCGpuQuad& G = C->Quads[K.A[2] + (q >> 1)]; const uint32 W = q & 1 ? G.Shade : G.Shape; First = K.A[2] - (W & 0x7ffff); const FIntVector B(W >> 19 & 15, W >> 23 & 15, W >> 27 & 15); bool bNo = false; for (int32 a = 0; a < 3; ++a) bNo |= (B[a] < L[a]) != ((Flags >> (a + 1) & 1) != 0); if (bNo) continue; }
					FFace F; FMCGpuVertex Fv[4]; MCFaces::Unpack(C->Quads[First], Fv); for (int32 k = 0; k < 4; ++k) { const FMCGpuVertex& G = Fv[k]; F.P[k] = FVector3f((G.PosXY & 0xffff) / 2048.0f - 1.0f + Cx * 16, (G.PosXY >> 16) / 2048.0f - 1.0f + Sec * 16, (G.PosZLight & 0xffff) / 2048.0f - 1.0f + Cz * 16); } F.N = ((F.P[1] - F.P[0]) ^ (F.P[2] - F.P[0])).GetSafeNormal(); if (((Eye - F.P[0]) | F.N) > 0) { I.F.Add(F); ++Seen; }
				}
			}
			for (const auto& Vs : V) for (int32 q = 0; q < Vs.Num(); q += 4) { const FVector3f Q = Vs[q].Pos / 16.0f + FVector3f(Cx * 16, 0, Cz * 16), Nn = (Vs[q + 1].Pos - Vs[q].Pos) ^ (Vs[q + 2].Pos - Vs[q].Pos); if (((Eye - Q) | Nn.GetSafeNormal()) > 0.0006f) ++Made; }
		}
		if (Seen < Made) Lost += Made - Seen; Inst.Sort([](const FInst& A, const FInst& B) { return A.Key < B.Key; }); for (FInst& I : Inst) Draw.Append(I.F);
		for (int32 r = 0; r < 400; ++r)
		{
			const FVector3f To(Rnd.FRandRange(0.0f, N * 16.0f), Rnd.FRandRange(0.0f, H * 16.0f), Rnd.FRandRange(0.0f, N * 16.0f)), D = (To - Eye).GetSafeNormal(); float Near = 1e9f;
			for (const FFace& F : Draw) { const float Dn = D | F.N; if (Dn > -1e-4f) continue; const float T = ((F.P[0] - Eye) | F.N) / Dn; if (T <= 0) continue; const FVector3f Q = Eye + D * T; bool bIn = true; for (int32 k = 0; k < 4; ++k) bIn &= (((F.P[(k + 1) & 3] - F.P[k]) ^ (Q - F.P[k])) | F.N) > 1e-4f; if (!bIn) continue; ++Hits; if (T > Near + 0.004f) ++Wrong; Near = FMath::Min(Near, T); }
		}
	}
	UE_LOG(LogMCTerrain, Log, TEXT("CLEARORDER: %d scenes, %lld faces met by rays, %lld in the wrong order, %lld faces lost"), Rounds, Hits, Wrong, Lost);
}));

static TAutoConsoleVariable<float> CVarLodFar(TEXT("mc.world.lodfar"), 72.0f, TEXT("chunks: up to here simple far land is made of blocks of two, beyond of four"), ECVF_RenderThreadSafe);
void MCTerrainGpu_Join(FMCGpuColumn& Near, const FMCGpuColumn& Far) { for (FMCGpuCluster& K : Near.Clusters) K.A[3] |= 1u << 23; const uint32 From = Near.Quads.Num(); Near.Quads.Append(Far.Quads); for (FMCGpuCluster K : Far.Clusters) { K.A[2] += From; K.A[3] |= 1u << 24; Near.Clusters.Add(K); } }
TSharedPtr<FMCGpuColumn> MCTerrainGpu_Pack(int32 ChunkX, int32 ChunkZ, int32 NumVerts, TFunctionRef<FMCGpuSourceVertex(int32)> Get, int32 AtlasW, int32 AtlasH)
{ MC_MEM("Faces");
	TSharedPtr<FMCGpuColumn> Out = MakeShared<FMCGpuColumn>(); const int32 Quads = NumVerts / 4; if (!Quads) return Out;
	struct FQ { int32 Quad, Section, Facing; }; TArray<FQ> Order; Order.Reserve(Quads); TArray<FMCGpuSourceVertex> V; V.SetNumUninitialized(Quads * 4);
	for (int32 i = 0; i < Quads * 4; ++i) V[i] = Get(i);
	for (int32 q = 0; q < Quads; ++q)
	{
		const FVector3f A = V[q * 4].Pos, B = V[q * 4 + 1].Pos, C = V[q * 4 + 2].Pos, D = V[q * 4 + 3].Pos, N = ((B - A) ^ (C - A)).GetSafeNormal(); int32 F = 6;
		// one of the six directions only when the whole quad is flat and looks exactly that way; everything else is always drawn
		if (FMath::Abs(N | (D - A)) < 0.01f) { if (N.X < -0.9999f) F = 0; else if (N.X > 0.9999f) F = 1; else if (N.Y < -0.9999f) F = 2; else if (N.Y > 0.9999f) F = 3; else if (N.Z < -0.9999f) F = 4; else if (N.Z > 0.9999f) F = 5; }
		{ const uint16 Up = (uint16)FMath::Clamp(FMath::RoundToInt32((FMath::Max(FMath::Max(A.Y, B.Y), FMath::Max(C.Y, D.Y)) / 16.0f + 64.0f) * 2.0f), 1, 1023); const int32 X0 = FMath::Clamp((int32)(FMath::Min(A.X, C.X) / 64.0f + 0.01f), 0, 3), X1 = FMath::Clamp((int32)(FMath::Max(A.X, C.X) / 64.0f - 0.01f), 0, 3), Z0 = FMath::Clamp((int32)(FMath::Min(A.Z, C.Z) / 64.0f + 0.01f), 0, 3), Z1 = FMath::Clamp((int32)(FMath::Max(A.Z, C.Z) / 64.0f - 0.01f), 0, 3); for (int32 z = Z0; z <= Z1; ++z) for (int32 x = X0; x <= X1; ++x) Out->High[z * 4 + x] = FMath::Max(Out->High[z * 4 + x], Up); }
		// a face on the edge between two sections belongs to the block behind it
		Order.Add({ q, FMath::FloorToInt32(((A.Y + C.Y) * 0.5f - N.Y * 0.5f) / 256.0f), F });
	}
	Order.StableSort([](const FQ& A, const FQ& B) { return A.Section != B.Section ? A.Section < B.Section : A.Facing < B.Facing; });
	Out->Quads.Reserve(Quads); Out->Half = MCFaces::Now(); FMCGpuVertex Four[4]; int32 At = 0;
	while (At < Quads)
	{
		int32 End = At + 1; while (End < Quads && End - At < GMCQuads && Order[End].Section == Order[At].Section && Order[End].Facing == Order[At].Facing) ++End;
		const int32 Sec = Order[At].Section; const float BaseY = Sec * 256.0f; FVector3f Lo(1e9f), Hi(-1e9f); FMCGpuCluster K; K.A[2] = Out->Quads.Num();
		for (int32 i = At; i < End; ++i) for (int32 c = 0; c < 4; ++c)
		{
			const FMCGpuSourceVertex& S = V[Order[i].Quad * 4 + c]; const FVector3f P(S.Pos.X / 16.0f, (S.Pos.Y - BaseY) / 16.0f, S.Pos.Z / 16.0f); Lo = FVector3f::Min(Lo, P); Hi = FVector3f::Max(Hi, P);
			const auto Fix = [](float F) { return (uint32)FMath::Clamp(FMath::RoundToInt32((F + 1.0f) * 2048.0f), 0, 65535); }; FMCGpuVertex& G = Four[c];
			G.PosXY = Fix(P.X) | Fix(P.Y) << 16; G.PosZLight = Fix(P.Z) | (uint32)S.BlockLight << 16 | (uint32)S.SkyLight << 24;
			G.UV = (uint32)FMath::Clamp(FMath::RoundToInt32(S.UV.X * AtlasW * 16.0f), 0, 65535) | (uint32)FMath::Clamp(FMath::RoundToInt32(S.UV.Y * AtlasH * 16.0f), 0, 65535) << 16;
			G.Color = (uint32)S.Color.R | (uint32)S.Color.G << 8 | (uint32)S.Color.B << 16 | (uint32)(S.Color.A < 128 ? S.Color.A : 255 - FMath::Min<int32>(S.LightColor, 127)) << 24 /* 1..127: it hangs (MCHang_At) */; if (c == 3) Out->Quads.Add(MCFaces::Pack(Four, Out->Half));
		}
		const uint32 Y = (uint32)Sec & 0xffff; K.A[0] = ((uint32)ChunkX & 0xffffff) | (Y & 0xff) << 24; K.A[1] = ((uint32)ChunkZ & 0xffffff) | (Y >> 8) << 24; K.A[3] = (uint32)(End - At) | (uint32)Order[At].Facing << 8;
		const auto Byte = [](float F, bool bUp) { return (uint32)FMath::Clamp(bUp ? FMath::CeilToInt32((F + 1.0f) * 8.0f) : FMath::FloorToInt32((F + 1.0f) * 8.0f), 0, 255); };
		K.B[0] = Byte(Lo.X, false) | Byte(Lo.Y, false) << 8 | Byte(Lo.Z, false) << 16; K.B[1] = Byte(Hi.X, true) | Byte(Hi.Y, true) << 8 | Byte(Hi.Z, true) << 16; const float NoFade = -1.0f; FMemory::Memcpy(&K.B[2], &NoFade, 4);
		Out->Clusters.Add(K); At = End;
	}
	return Out;
}

// ---- compute passes ----
class FMCTerrainCullBase : public FGlobalShader
{
public:
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_SRV(StructuredBuffer<uint4>, Clusters)
		SHADER_PARAMETER_UAV(RWStructuredBuffer<uint>, RWVisible)
		SHADER_PARAMETER_UAV(RWBuffer<uint>, RWArgs)
		SHADER_PARAMETER_UAV(RWBuffer<uint>, RWClampArgs)
		SHADER_PARAMETER(uint32, NumClusters)
		SHADER_PARAMETER(uint32, MaxVisible)
		SHADER_PARAMETER(uint32, bOcclusion)
		SHADER_PARAMETER(uint32, Kinds)
		SHADER_PARAMETER(FVector3f, CameraBlocks)
		SHADER_PARAMETER(FIntVector, OriginSection)
		SHADER_PARAMETER_ARRAY(FVector4f, Planes, [16])
		SHADER_PARAMETER(uint32, bShadow)
		SHADER_PARAMETER(FVector3f, LightDir)
		SHADER_PARAMETER(float, DrawDistance)
		SHADER_PARAMETER(float, LodFar)
		SHADER_PARAMETER_TEXTURE(Texture2D<float>, Hzb)
		SHADER_PARAMETER(FMatrix44f, PrevToClip)
		SHADER_PARAMETER(FVector2f, HzbSize)
		SHADER_PARAMETER(FVector3f, PrevCamera)
	END_SHADER_PARAMETER_STRUCT()
	FMCTerrainCullBase() = default;
	FMCTerrainCullBase(const ShaderMetaType::CompiledShaderInitializerType& I) : FGlobalShader(I) {}
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5); }
};
class FMCTerrainInitCS : public FMCTerrainCullBase { public: DECLARE_GLOBAL_SHADER(FMCTerrainInitCS); SHADER_USE_PARAMETER_STRUCT(FMCTerrainInitCS, FMCTerrainCullBase); };
class FMCTerrainCullCS : public FMCTerrainCullBase { public: DECLARE_GLOBAL_SHADER(FMCTerrainCullCS); SHADER_USE_PARAMETER_STRUCT(FMCTerrainCullCS, FMCTerrainCullBase); };
class FMCTerrainClampCS : public FMCTerrainCullBase { public: DECLARE_GLOBAL_SHADER(FMCTerrainClampCS); SHADER_USE_PARAMETER_STRUCT(FMCTerrainClampCS, FMCTerrainCullBase); };
IMPLEMENT_GLOBAL_SHADER(FMCTerrainInitCS, "/MCTerrain/MCTerrainCull.usf", "InitCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FMCTerrainCullCS, "/MCTerrain/MCTerrainCull.usf", "CullCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FMCTerrainClampCS, "/MCTerrain/MCTerrainCull.usf", "ClampCS", SF_Compute);

class FMCTerrainSortBase : public FGlobalShader // MCTerrainSort.usf
{
public:
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FMCTerrainCullBase::FParameters, Cull)
		SHADER_PARAMETER_UAV(RWStructuredBuffer<uint>, RWCount)
		SHADER_PARAMETER_UAV(RWStructuredBuffer<uint>, RWSum)
		SHADER_PARAMETER_UAV(RWStructuredBuffer<uint2>, RWFound)
		SHADER_PARAMETER_UAV(RWBuffer<uint>, RWGroups)
		SHADER_PARAMETER(uint32, PoolBits)
		SHADER_PARAMETER(FIntVector, CameraCell)
	END_SHADER_PARAMETER_STRUCT()
	FMCTerrainSortBase() = default;
	FMCTerrainSortBase(const ShaderMetaType::CompiledShaderInitializerType& I) : FGlobalShader(I) {}
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5); }
};
#define MC_SORT_SHADER(Name, Entry) class Name : public FMCTerrainSortBase { public: DECLARE_GLOBAL_SHADER(Name); SHADER_USE_PARAMETER_STRUCT(Name, FMCTerrainSortBase); }; IMPLEMENT_GLOBAL_SHADER(Name, "/MCTerrain/MCTerrainSort.usf", Entry, SF_Compute);
MC_SORT_SHADER(FMCSortClearCS, "ClearCS") MC_SORT_SHADER(FMCSortFindCS, "FindCS") MC_SORT_SHADER(FMCSortSumCS, "SumCS") MC_SORT_SHADER(FMCSortRunCS, "RunCS") MC_SORT_SHADER(FMCSortPlacesCS, "PlacesCS") MC_SORT_SHADER(FMCSortPutCS, "PutCS")
static constexpr int32 GMCSortKeys = 768 * 256, GMCSortPools = 8; // MC_SORT_KEYS

class FMCTerrainRebaseCS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FMCTerrainRebaseCS); SHADER_USE_PARAMETER_STRUCT(FMCTerrainRebaseCS, FGlobalShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_UAV(RWStructuredBuffer<uint4>, RWClusters)
		SHADER_PARAMETER(uint32, RebaseFirst)
		SHADER_PARAMETER(uint32, RebaseCount)
		SHADER_PARAMETER(uint32, RebaseDelta)
	END_SHADER_PARAMETER_STRUCT()
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5); }
};
IMPLEMENT_GLOBAL_SHADER(FMCTerrainRebaseCS, "/MCTerrain/MCTerrainCull.usf", "RebaseCS", SF_Compute);

class FMCTerrainHzbBase : public FGlobalShader
{
public:
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SceneDepth)
		SHADER_PARAMETER(FIntVector4, SourceRect)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float>, Parent)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float>, Out)
		SHADER_PARAMETER(FIntPoint, OutSize)
	END_SHADER_PARAMETER_STRUCT()
	FMCTerrainHzbBase() = default;
	FMCTerrainHzbBase(const ShaderMetaType::CompiledShaderInitializerType& I) : FGlobalShader(I) {}
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5); }
};
class FMCTerrainHzbFirstCS : public FMCTerrainHzbBase { public: DECLARE_GLOBAL_SHADER(FMCTerrainHzbFirstCS); SHADER_USE_PARAMETER_STRUCT(FMCTerrainHzbFirstCS, FMCTerrainHzbBase); };
class FMCTerrainHzbNextCS : public FMCTerrainHzbBase { public: DECLARE_GLOBAL_SHADER(FMCTerrainHzbNextCS); SHADER_USE_PARAMETER_STRUCT(FMCTerrainHzbNextCS, FMCTerrainHzbBase); };
IMPLEMENT_GLOBAL_SHADER(FMCTerrainHzbFirstCS, "/MCTerrain/MCTerrainHzb.usf", "FirstCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FMCTerrainHzbNextCS, "/MCTerrain/MCTerrainHzb.usf", "NextCS", SF_Compute);

static TAutoConsoleVariable<int32> CVarMCTerrainOcclusion(TEXT("mc.terrain.occlusion"), 1, TEXT("1: terrain that was hidden in the last picture is not drawn"), ECVF_RenderThreadSafe);

// The depth of the last picture and how it was seen.
struct FMCTerrainSeen { TRefCountPtr<IPooledRenderTarget> Hzb; FIntPoint Size = FIntPoint::ZeroValue; FMatrix ToClip = FMatrix::Identity; FVector Camera = FVector::ZeroVector; uint32 Frame = 0; };
static FMCTerrainSeen GMCTerrainSeen; static bool GMCTerrainLit = false; // render thread; GMCTerrainLit: UMCTerrainGpuComponent::SetLit

class FMCTerrainViewExtension : public FSceneViewExtensionBase
{
public:
	FMCTerrainViewExtension(const FAutoRegister& R) : FSceneViewExtensionBase(R) {}
	virtual void SetupViewFamily(FSceneViewFamily&) override {} virtual void SetupView(FSceneViewFamily&, FSceneView&) override {} virtual void BeginRenderViewFamily(FSceneViewFamily&) override {}
	virtual void PreRenderBasePass_RenderThread(FRDGBuilder& G, bool) override; // the shadow cascades are known by now and not drawn yet
	virtual void PrePostProcessPass_RenderThread(FRDGBuilder& G, const FSceneView& View, const FPostProcessingInputs& In) override
	{
		if (!GMCTerrainLit && In.SceneTextures) TakeDepth(G, View, (*In.SceneTextures)->SceneDepthTexture);
	}
	// the realistic look: its water writes depth, and the ground below would count as hidden, so the depth is taken before the water comes
	virtual void PostRenderBasePassDeferred_RenderThread(FRDGBuilder& G, FSceneView& View, const FRenderTargetBindingSlots& Targets, TRDGUniformBufferRef<FSceneTextureUniformParameters>) override { if (GMCTerrainLit) TakeDepth(G, View, Targets.DepthStencil.GetTexture()); }
	void TakeDepth(FRDGBuilder& G, const FSceneView& View, FRDGTextureRef Depth)
	{
		if (!View.bIsSceneCapture) Take(G, UE::FXRenderingUtils::GetRawViewRectUnsafe(View), View.ViewMatrices.GetTranslatedViewProjectionMatrix(), View.ViewMatrices.GetViewOrigin(), Depth);
	}
	static void Take(FRDGBuilder& G, const FIntRect& Rect, const FMatrix& ToClip, const FVector& Eye, FRDGTextureRef Depth)
	{
		if (!CVarMCTerrainOcclusion.GetValueOnRenderThread() || !Depth) return; if (Rect.Width() < 16 || Rect.Height() < 16) return;
		const FIntPoint Size(FMath::RoundUpToPowerOfTwo(FMath::DivideAndRoundUp(Rect.Width(), 2)), FMath::RoundUpToPowerOfTwo(FMath::DivideAndRoundUp(Rect.Height(), 2))); const int32 Levels = FMath::FloorLog2(FMath::Max(Size.X, Size.Y)) + 1;
		const FRDGTextureRef T = G.CreateTexture(FRDGTextureDesc::Create2D(Size, PF_R32_FLOAT, FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV, Levels), TEXT("MCTerrain.Hzb")); const FGlobalShaderMap* Map = GetGlobalShaderMap(GMaxRHIFeatureLevel);
		for (int32 L = 0; L < Levels; ++L)
		{
			auto* P = G.AllocParameters<FMCTerrainHzbBase::FParameters>(); P->OutSize = FIntPoint(FMath::Max(Size.X >> L, 1), FMath::Max(Size.Y >> L, 1)); P->Out = G.CreateUAV(FRDGTextureUAVDesc(T, L)); P->SceneDepth = Depth; P->SourceRect = FIntVector4(Rect.Min.X, Rect.Min.Y, Rect.Width(), Rect.Height());
			const FIntVector Groups = FComputeShaderUtils::GetGroupCount(P->OutSize, 8);
			if (!L) { TShaderMapRef<FMCTerrainHzbFirstCS> S(Map); FComputeShaderUtils::AddPass(G, RDG_EVENT_NAME("MCTerrainHzb"), S, P, Groups); }
			else { P->Parent = G.CreateSRV(FRDGTextureSRVDesc::CreateForMipLevel(T, L - 1)); TShaderMapRef<FMCTerrainHzbNextCS> S(Map); FComputeShaderUtils::AddPass(G, RDG_EVENT_NAME("MCTerrainHzb"), S, P, Groups); }
		}
		G.QueueTextureExtraction(T, &GMCTerrainSeen.Hzb); GMCTerrainSeen.Size = Size; GMCTerrainSeen.ToClip = ToClip; GMCTerrainSeen.Camera = Eye; GMCTerrainSeen.Frame = GFrameNumberRenderThread;
	}
};
static TSharedPtr<FMCTerrainViewExtension, ESPMode::ThreadSafe> GMCTerrainExtension;
static void MCTerrain_Release() { MCFaces::Release(); MCUltra_Release(); MCLitVoxel_Release(); ReleaseCard(); GMCTerrainExtension.Reset(); ENQUEUE_RENDER_COMMAND(MCTerrainRelease)([](FRHICommandListImmediate&) { GMCTerrainSeen = FMCTerrainSeen(); }); FlushRenderingCommands(); } // statics outlive the graphics system

// ---- the faces on the card, render thread ----
struct FMCTerrainList // what one shadow cascade sees of a memory block
{
	FBufferRHIRef Visible, Args; FShaderResourceViewRHIRef VisibleSRV; FUnorderedAccessViewRHIRef VisibleUAV, ArgsUAV;
	void Init(FRHICommandListBase& R)
	{
		Visible = R.CreateBuffer(FRHIBufferCreateDesc::CreateStructured(TEXT("MCTerrain.ShadowVisible"), GMCMaxVisible * 4, 4).AddUsage(EBufferUsageFlags::ShaderResource | EBufferUsageFlags::UnorderedAccess).SetInitialState(ERHIAccess::SRVMask));
		VisibleSRV = R.CreateShaderResourceView(Visible, FRHIViewDesc::CreateBufferSRV().SetTypeFromBuffer(Visible)); VisibleUAV = R.CreateUnorderedAccessView(Visible, FRHIViewDesc::CreateBufferUAV().SetTypeFromBuffer(Visible));
		Args = R.CreateBuffer(FRHIBufferCreateDesc::CreateVertex<uint32>(TEXT("MCTerrain.ShadowArgs"), 5).AddUsage(EBufferUsageFlags::UnorderedAccess | EBufferUsageFlags::DrawIndirect).SetInitialState(ERHIAccess::IndirectArgs));
		ArgsUAV = R.CreateUnorderedAccessView(Args, FRHIViewDesc::CreateBufferUAV().SetType(FRHIViewDesc::EBufferType::Typed).SetFormat(PF_R32_UINT));
	}
};
struct FMCTerrainPool
{
	TArray<FMCTerrainList> Shadow; // only while the realistic look is on: 1 MB each
	FBufferRHIRef Verts, Clusters, Visible, Args; FShaderResourceViewRHIRef VertsSRV, ClustersSRV, VisibleSRV; FUnorderedAccessViewRHIRef VisibleUAV, ArgsUAV, ClustersUAV;
	FSpanAllocator VertSpans{ true }, ClusterSpans{ true }; TUniquePtr<FRHIGPUBufferReadback> Asked; int32 Drawn = 0, Live = 0, Tight = 0; uint32 TightAt = 0; bool bClosed = false; int64 UsedVerts = 0; uint32 Room = GMCPoolVerts; /* vertices it can hold */ // Drawn: clusters in a recent picture, read back from the arguments
	void Init(FRHICommandListBase& R)
	{
		const auto Make = [&R](const TCHAR* Name, uint32 Bytes, uint32 Stride, EBufferUsageFlags Extra) { return R.CreateBuffer(FRHIBufferCreateDesc::CreateStructured(Name, Bytes, Stride).AddUsage(EBufferUsageFlags::ShaderResource | Extra).SetInitialState(ERHIAccess::SRVMask)); };
		const auto View = [&R](FRHIBuffer* B) { return R.CreateShaderResourceView(B, FRHIViewDesc::CreateBufferSRV().SetTypeFromBuffer(B)); };
		const int32 Sm = FMath::Clamp(CVarSmall.GetValueOnAnyThread(), 0, 3); Room = Sm ? GMCPoolVerts >> (Sm + 1) : GMCPoolVerts; /* 2 and 3: half of that again, only for tests with many blocks */ Verts = Make(TEXT("MCTerrain.Faces"), Room * GMCFaceBytes, 16, EBufferUsageFlags::Static); Clusters = Make(TEXT("MCTerrain.Clusters"), GMCPoolClusters * 32, 16, EBufferUsageFlags::Static | EBufferUsageFlags::UnorderedAccess);
		Visible = Make(TEXT("MCTerrain.Visible"), GMCMaxVisible * 4, 4, EBufferUsageFlags::UnorderedAccess); VertsSRV = View(Verts); ClustersSRV = View(Clusters); VisibleSRV = View(Visible);
		ClustersUAV = R.CreateUnorderedAccessView(Clusters, FRHIViewDesc::CreateBufferUAV().SetTypeFromBuffer(Clusters));
		VisibleUAV = R.CreateUnorderedAccessView(Visible, FRHIViewDesc::CreateBufferUAV().SetTypeFromBuffer(Visible));
		Args = R.CreateBuffer(FRHIBufferCreateDesc::CreateVertex<uint32>(TEXT("MCTerrain.Args"), 5).AddUsage(EBufferUsageFlags::UnorderedAccess | EBufferUsageFlags::DrawIndirect | EBufferUsageFlags::SourceCopy).SetInitialState(ERHIAccess::IndirectArgs));
		ArgsUAV = R.CreateUnorderedAccessView(Args, FRHIViewDesc::CreateBufferUAV().SetType(FRHIViewDesc::EBufferType::Typed).SetFormat(PF_R32_UINT));
	}
	static int64 Bytes() { return (int64)GMCPoolVerts * GMCFaceBytes + (int64)GMCPoolClusters * 32 + (int64)GMCMaxVisible * 4; }
};

struct FMCTerrainSorter // the one list of a scene whose faces are drawn from far to near: all memory blocks together
{
	FBufferRHIRef Count, Sum, Found, Groups, Visible, Args; FUnorderedAccessViewRHIRef CountUAV, SumUAV, FoundUAV, GroupsUAV, VisibleUAV, ArgsUAV; FShaderResourceViewRHIRef VisibleSRV; TUniquePtr<FRHIGPUBufferReadback> Asked; int32 Drawn = 0;
	void Init(FRHICommandListBase& R)
	{
		const auto Make = [&R](const TCHAR* Name, uint32 Num, uint32 Stride, FBufferRHIRef& B, FUnorderedAccessViewRHIRef& U, ERHIAccess State) { B = R.CreateBuffer(FRHIBufferCreateDesc::CreateStructured(Name, Num * Stride, Stride).AddUsage(EBufferUsageFlags::ShaderResource | EBufferUsageFlags::UnorderedAccess).SetInitialState(State)); U = R.CreateUnorderedAccessView(B, FRHIViewDesc::CreateBufferUAV().SetTypeFromBuffer(B)); };
		Make(TEXT("MCTerrain.SortCount"), GMCSortKeys, 4, Count, CountUAV, ERHIAccess::UAVCompute); Make(TEXT("MCTerrain.SortSum"), GMCSortKeys / 256 * 2, 4, Sum, SumUAV, ERHIAccess::UAVCompute); Make(TEXT("MCTerrain.SortFound"), GMCMaxVisible, 8, Found, FoundUAV, ERHIAccess::UAVCompute); Make(TEXT("MCTerrain.SortVisible"), GMCMaxVisible, 4, Visible, VisibleUAV, ERHIAccess::SRVMask); VisibleSRV = R.CreateShaderResourceView(Visible, FRHIViewDesc::CreateBufferSRV().SetTypeFromBuffer(Visible));
		const auto Ind = [&R](const TCHAR* Name, uint32 Num, FBufferRHIRef& B, FUnorderedAccessViewRHIRef& U) { B = R.CreateBuffer(FRHIBufferCreateDesc::CreateVertex<uint32>(Name, Num).AddUsage(EBufferUsageFlags::UnorderedAccess | EBufferUsageFlags::DrawIndirect | EBufferUsageFlags::SourceCopy).SetInitialState(ERHIAccess::IndirectArgs)); U = R.CreateUnorderedAccessView(B, FRHIViewDesc::CreateBufferUAV().SetType(FRHIViewDesc::EBufferType::Typed).SetFormat(PF_R32_UINT)); };
		Ind(TEXT("MCTerrain.SortGroups"), 4, Groups, GroupsUAV); Ind(TEXT("MCTerrain.SortArgs"), 5, Args, ArgsUAV);
	}
};
// How high the land lies, 4 x 4 blocks a texel, 4096 blocks round and round, for all chunks that are on the card (render thread). The rays of ULTRA reach 32 chunks; beyond them the sun's shadows of hills and forests come from here
namespace
{
	constexpr int32 GMCHighN = 1024; struct FMCHeights { TArray<uint16> Of; TBitArray<> Dirty; int32 Num = 0, Next = 0; FTextureRHIRef Tex; } GMCHeights;
	void MCHeights_Set(int64 Key, const uint16 (&H)[16]) { FMCHeights& G = GMCHeights; if (!G.Of.Num()) { G.Of.SetNumZeroed(GMCHighN * GMCHighN); G.Dirty.Init(false, GMCHighN / 4); } const int32 X = ((int32)(Key >> 32) & 255) * 4, Z = ((int32)(uint32)(Key & 0xffffffff) & 255); for (int32 z = 0; z < 4; ++z) for (int32 x = 0; x < 4; ++x) G.Of[(Z * 4 + z) * GMCHighN + X + x] = (uint16)(H[z * 4 + x] * 64); if (!G.Dirty[Z]) { G.Dirty[Z] = true; ++G.Num; } }
	void MCHeights_Clear() { FMCHeights& G = GMCHeights; if (!G.Of.Num()) return; FMemory::Memzero(G.Of.GetData(), G.Of.Num() * 2); G.Dirty.Init(true, GMCHighN / 4); G.Num = GMCHighN / 4; }
}
FRHITexture* MCHeights_Texture(FRHICommandListImmediate& R) // called once a frame by ULTRA: brings some of the rows that have changed, 8 KB each
{
	FMCHeights& G = GMCHeights; if (!G.Of.Num()) return nullptr; if (!G.Tex) { G.Tex = R.CreateTexture(FRHITextureCreateDesc::Create2D(TEXT("MCHeights"), GMCHighN, GMCHighN, PF_G16).SetFlags(ETextureCreateFlags::ShaderResource).SetInitialState(ERHIAccess::SRVMask)); G.Dirty.Init(true, GMCHighN / 4); G.Num = GMCHighN / 4; }
	for (int32 n = 0, Left = 12; n < GMCHighN / 4 && G.Num > 0 && Left > 0; ++n) { G.Next = (G.Next + 1) & (GMCHighN / 4 - 1); if (!G.Dirty[G.Next]) continue; G.Dirty[G.Next] = false; --G.Num; --Left; R.UpdateTexture2D(G.Tex, 0, FUpdateTextureRegion2D(0, G.Next * 4, 0, 0, GMCHighN, 4), GMCHighN * 2, (const uint8*)&G.Of[G.Next * 4 * GMCHighN]); }
	return G.Tex;
}

struct FMCTerrainPart : public FMCUltraTerrain // the water or the glass of a scene that holds both, as the rays of ULTRA see it
{
	TWeakPtr<class FMCTerrainScene, ESPMode::ThreadSafe> Of; virtual int32 NumPools() const override; virtual bool Pool(int32 i, FRHIBuffer*& V, FRHIBuffer*& C, FRHIShaderResourceView*& SRV) const override;
};

static TAutoConsoleVariable<int32> CVarMCTerrainWater(TEXT("mc.test.water"), 0, TEXT("Test: 1 counts in every picture the columns whose ground is drawn while their water is missing (log WATERCHECK, every 100 pictures)"), ECVF_RenderThreadSafe);

class FMCTerrainScene : public TSharedFromThis<FMCTerrainScene, ESPMode::ThreadSafe>, public FMCUltraTerrain
{
public:
	using FSlot = FMCGpuSlot; uint32 LastStamp = 0; // for ULTRA (MCUltra.h)
	virtual int32 NumPools() const override { return Pools.Num(); }
	virtual bool Pool(int32 i, FRHIBuffer*& V, FRHIBuffer*& C, FRHIShaderResourceView*& SRV) const override { if (!Pools.IsValidIndex(i) || !Pools[i]) return false; V = Pools[i]->Verts; C = Pools[i]->Clusters; SRV = Pools[i]->VertsSRV; return true; }
	TArray<TUniquePtr<FMCTerrainPool>> Pools; TMap<int64, TSharedPtr<FMCGpuColumn>> Waiting; // Waiting: the last word on a column that is not on the card yet
	FIntVector Origin = FIntVector::ZeroValue; float Distance = 1e6f, FadeSeconds = 0.0f; FVector4f Atlas = FVector4f(1, 1, 1, 1);
	mutable FCriticalSection StatLock; FMCGpuStats Told; int32 DrawnNow = 0; TArray<int64> Moves; int64 SumVerts = 0; int32 SumClusters = 0, MostPools = 1 << 20; bool bCloseOne = false, bPoolsChanged = false, bLit = false; FVector3f Light = FVector3f(0, -1, 0); uint32 ShadowFrame = 0; int32 ShadowNext = 0; // Pools: an entry is null after its block was given back
	TAtomic<int32> UploadBudget{ 16 * 1024 * 1024 }; // bytes a frame, against stutter
	TSharedPtr<FMCTerrainScene, ESPMode::ThreadSafe> Partner; bool bPartner = false; // Partner: water and glass of the same columns, uploaded together with this one; bPartner: it is somebody's partner and uploads when that one does
	TSharedPtr<FMCTerrainPart, ESPMode::ThreadSafe> Parts[2]; struct FCounts { int32 WaterVerts, WaterClusters, GlassVerts, GlassClusters; }; TMap<int64, FCounts> Counts; TUniquePtr<FMCTerrainSorter> Sorter; // only a scene of MCTerrainGpu_PackClear
	struct FHeld { FSlot S; uint32 Frame; int64 Key; }; TArray<FHeld> Held; int64 HeldVerts = 0; TSet<int64> Wet; // replaced faces that shapes of the rays may still point to: their places are given back a little later

	void NewPools() { TouchAll(); for (const auto& P : Parts) if (P) P->TouchAll(); }
	void FreeVerts(const FSlot& S) { MCFaces::Uses(S.Half, -1); FMCTerrainPool& P = *Pools[S.Pool]; P.VertSpans.Free(S.Verts, S.NumVerts); --P.Live; P.UsedVerts -= S.NumVerts; SumVerts -= S.NumVerts; }
	void Free(const FSlot& S, TArray<TPair<int32, FInt32Range>>& Cleared, bool bHold = false, int64 Key = 0)
	{
		if (S.Pool < 0) return; Pools[S.Pool]->ClusterSpans.Free(S.Clusters, S.NumClusters); SumClusters -= S.NumClusters; Cleared.Emplace(S.Pool, FInt32Range(S.Clusters, S.Clusters + S.NumClusters)); // no longer drawn from now on
		if (bHold) { Held.Add({ S, GFrameNumberRenderThread, Key }); HeldVerts += S.NumVerts; } else FreeVerts(S);
	}
	void LetGo(bool bAll) // 300 pictures or 32 MB
	{
		int32 N = 0; while (N < Held.Num() && (bAll || GFrameNumberRenderThread - Held[N].Frame > 300 || HeldVerts > 4 * 1024 * 1024)) { const FSlot& S = Held[N++].S; HeldVerts -= S.NumVerts; Olds.Remove(S.Stamp); Touch(Held[N - 1].Key); for (const auto& P : Parts) if (P) { P->Olds.Remove(S.Stamp); P->Touch(Held[N - 1].Key); } FreeVerts(S); } if (N) Held.RemoveAt(0, N, EAllowShrinking::No);
	}
	void CheckWater() // ground that says it has water over it, and no water there
	{
		static int32 Pictures = 0, Bad = 0, Most = 0; int32 Dry = 0; for (const int64 K : Wet) if (const FCounts* C = Partner->Counts.Find(K); !C || !C->WaterClusters || !Partner->Parts[0]->Slots.Contains(K)) ++Dry; Bad += Dry > 0; Most = FMath::Max(Most, Dry);
		if (++Pictures % 100 == 0) { UE_LOG(LogMCTerrain, Log, TEXT("WATERCHECK: %d pictures, %d with dry columns, at most %d of %d columns with water"), Pictures, Bad, Most, Wet.Num()); }
	}
	void Tell(int64 Key, const FSlot* S) // where water and glass of a column lie, for the rays
	{
		Touch(Key); if (!Parts[0]) return; const FCounts* C = S ? Counts.Find(Key) : nullptr; for (int32 k = 0; k < 2; ++k)
		{
			Parts[k]->Touch(Key); const int32 Nv = C ? (k ? C->GlassVerts : C->WaterVerts) : 0, Nc = C ? (k ? C->GlassClusters : C->WaterClusters) : 0; if (!Nc) { Parts[k]->Slots.Remove(Key); continue; }
			FSlot P = *S; P.NumVerts = Nv; P.NumClusters = Nc; if (k) { P.Verts += C->WaterVerts; P.Clusters += C->WaterClusters; } Parts[k]->Slots.Add(Key, P);
		}
	}
	void Upload(FRHICommandListImmediate& R, const TArray<int64>* First = nullptr, const TMap<int64, TSharedPtr<FMCGpuColumn>>* Later = nullptr) // once a frame, before the culling pass. First: these at once, whatever they weigh; Later: whose turn has not come in the other scene waits here too
	{
		CSV_SCOPED_TIMING_STAT_EXCLUSIVE(MCUpload); for (auto& P : Pools) if (P && P->Shadow.Num() != (bLit ? GMCShadowLists : 0)) { P->Shadow.Reset(); if (bLit) { P->Shadow.SetNum(GMCShadowLists); for (auto& L : P->Shadow) L.Init(R); } }
		if (Parts[0] && !Sorter) { Sorter = MakeUnique<FMCTerrainSorter>(); Sorter->Init(R); } LetGo(false); const bool bHold = MCUltra_WantsModels(); const auto Weight = [](const TSharedPtr<FMCGpuColumn>& C) { return C ? C->Quads.Num() * (int32)GMCFaceBytes + C->Clusters.Num() * 32 : 0; }; MCFaces::Upload(R);
		TArray<int64> Keys; int32 Left = UploadBudget;
		if (First) { for (const int64 K : *First) if (Waiting.Contains(K)) Keys.Add(K); for (const auto& W : Waiting) { if (Left <= 0) break; if (!Later->Contains(W.Key)) { Keys.Add(W.Key); Left -= Weight(W.Value); } } }
		else for (const auto& W : Waiting) { if (Left <= 0) break; Keys.Add(W.Key); Left -= Weight(W.Value); if (Partner) if (const auto* O = Partner->Waiting.Find(W.Key)) Left -= Weight(*O); }
		if (Partner) { Partner->Upload(R, &Keys, &Waiting); Keys.RemoveAll([this](int64 K) { return Partner->Waiting.Contains(K); }); } // ground and water of a column come in the same picture: until 2026-12-27 the ground lay dry until its water had its turn
		if (bCloseOne)
		{
			bCloseOne = false; int32 Best = -1, Open = 0; for (int32 i = 0; i < Pools.Num(); ++i) if (Pools[i] && !Pools[i]->bClosed) { ++Open; if (Best < 0 || Pools[i]->UsedVerts < Pools[Best]->UsedVerts) Best = i; }
			if (Open > 1) { Pools[Best]->bClosed = true; Moves.Reset(); for (const auto& K : Slots) if (K.Value.Pool == Best) Moves.Add(K.Key); }
		}
		TArray<TPair<int32, FInt32Range>> Cleared; int32 Refused = 0; if (Moves.Num()) { bPoolsChanged = true; if (!Move(R, Cleared)) ++Refused; }
		if (!Keys.Num() && !bPoolsChanged) { FScopeLock Lock(&StatLock); Told.Waiting = Waiting.Num(); return; } bPoolsChanged = false; struct FCopy { int32 Pool; bool bClusters; uint32 Dst, Src, Bytes; const void* From; }; TArray<FCopy> Copies; uint32 Total = 0; TArray<TSharedPtr<FMCGpuColumn>> Alive0; // written once, straight into the memory that the card reads: through an array of our own every byte went three times
		for (const int64 Key : Keys)
		{
			const TSharedPtr<FMCGpuColumn> C = Waiting.FindRef(Key); FSlot S; const bool bFull = C && C->Clusters.Num();
			if (bFull)
			{
				S.NumVerts = C->Quads.Num(); S.Half = C->Half; S.NumClusters = C->Clusters.Num(); S.Stamp = ++LastStamp; int32 Alive = 0; if (Refused < 64) Find(S);
				for (const auto& P : Pools) if (P) ++Alive;
				if (S.Pool < 0 && Alive < FMath::Min(MostPools, Parts[0] ? GMCSortPools : 1 << 20) && Refused < 64) { int32 At = Pools.IndexOfByPredicate([](const TUniquePtr<FMCTerrainPool>& P) { return !P; }); if (At < 0) At = Pools.AddDefaulted(); Pools[At] = MakeUnique<FMCTerrainPool>(); Pools[At]->Init(R); NewPools(); TryTake(At, S); }
				if (S.Pool < 0 && Held.Num()) { LetGo(true); for (const auto& P : Pools) if (P) P->TightAt = 0; Find(S); }
				if (S.Pool < 0) { ++Refused; continue; } // no room: it waits, and what was there before stays
			}
			if (const FSlot* Old = Slots.Find(Key))
			{
				if (bHold) { Olds.Add(Old->Stamp, *Old); for (const auto& P : Parts) if (P) if (const FSlot* O = P->Slots.Find(Key)) P->Olds.Add(O->Stamp, *O); }
				Free(*Old, Cleared, bHold, Key); Slots.Remove(Key);
			}
			if (bFull)
			{
				for (FMCGpuCluster& K : C->Clusters) K.A[2] += S.Verts;
				const auto Add = [&](const void* From, uint32 Bytes, bool bClusters, uint32 Dst) { Copies.Add({ S.Pool, bClusters, Dst, Total, Bytes, From }); Total += Bytes; }; Alive0.Add(C);
				Add(C->Quads.GetData(), S.NumVerts * GMCFaceBytes, false, S.Verts * GMCFaceBytes); Add(C->Clusters.GetData(), S.NumClusters * 32, true, S.Clusters * 32); Slots.Add(Key, S); if (Parts[0]) Counts.Add(Key, { C->WaterQuads, C->WaterClusters, C->GlassQuads, C->GlassClusters });
			}
			else Counts.Remove(Key); if (Partner) { if (bFull && C->bWet) Wet.Add(Key); else Wet.Remove(Key); }
			if (bFull && !Parts[0]) MCHeights_Set(Key, C->High); Tell(Key, bFull ? &S : nullptr); Waiting.Remove(Key);
		}
		// places that were given back and not filled again: zero quads, the culling pass passes over them
		int32 Most = 0; for (const auto& C : Cleared) Most = FMath::Max(Most, C.Value.Size<int32>()); const uint32 Zero = Total, Size = Total + Most * 32; TArray<FCopy> All; All.Reserve(Cleared.Num() + Copies.Num()); for (const auto& C : Cleared) All.Add({ C.Key, true, (uint32)C.Value.GetLowerBoundValue() * 32, Zero, (uint32)C.Value.Size<int32>() * 32, nullptr }); All.Append(Copies);
		if (All.Num())
		{
			FBufferRHIRef Staging = R.CreateBuffer(FRHIBufferCreateDesc::CreateStructured(TEXT("MCTerrain.Upload"), Align(Size, 16u), 16).AddUsage(EBufferUsageFlags::Volatile | EBufferUsageFlags::ShaderResource).SetInitialState(ERHIAccess::CopySrc));
			uint8* To = (uint8*)R.LockBuffer(Staging, 0, Align(Size, 16u), RLM_WriteOnly); for (const FCopy& C : Copies) FMemory::Memcpy(To + C.Src, C.From, C.Bytes); FMemory::Memzero(To + Zero, Most * 32); R.UnlockBuffer(Staging);
			TArray<FRHITransitionInfo> In, Back; for (const auto& P : Pools) if (P) for (FRHIBuffer* B : { P->Verts.GetReference(), P->Clusters.GetReference() }) { In.Emplace(B, ERHIAccess::SRVMask, ERHIAccess::CopyDest); Back.Emplace(B, ERHIAccess::CopyDest, ERHIAccess::SRVMask); }
			R.Transition(In); for (const FCopy& C : All) R.CopyBufferRegion(C.bClusters ? Pools[C.Pool]->Clusters : Pools[C.Pool]->Verts, C.Dst, Staging, C.Src, C.Bytes); R.Transition(Back);
		}
		for (auto& P : Pools) if (P && P->bClosed && !P->Live) { P.Reset(); NewPools(); }
		FMCGpuStats S; S.Columns = Slots.Num(); S.Refused = Refused; S.Waiting = Waiting.Num(); if (Parts[0]) { S.WaterColumns = Parts[0]->Slots.Num(); S.GlassColumns = Parts[1]->Slots.Num(); } for (const auto& P : Pools) if (P) { ++S.Pools; if (P->bClosed) ++S.Closed; else S.FreeBytes += ((int64)P->Room - P->UsedVerts) * GMCFaceBytes; S.TotalBytes += FMCTerrainPool::Bytes() - ((int64)GMCPoolVerts - P->Room) * GMCFaceBytes; } S.VertexBytes = SumVerts * GMCFaceBytes; S.Clusters = SumClusters; S.Quads = (int32)SumVerts; FScopeLock Lock(&StatLock); Told = S;
	}
private:

	// A closed memory block is emptied on the card itself, a few columns a frame; then it is given back. false = there is no room elsewhere: it stays in use.
	bool Move(FRHICommandListImmediate& R, TArray<TPair<int32, FInt32Range>>& Cleared)
	{
		struct FMove { FSlot From, To; }; TArray<FMove> Todo; int64 Bytes = 0; bool bRoom = true;
		while (Moves.Num() && Todo.Num() < 64 && Bytes < 16 * 1024 * 1024)
		{
			const int64 Key = Moves.Last(); FSlot* Old = Slots.Find(Key); if (!Old || !Pools[Old->Pool]->bClosed) { Moves.Pop(); continue; }
			FSlot S = *Old; S.Pool = -1; Find(S);
			if (S.Pool < 0) { Pools[Old->Pool]->bClosed = false; Moves.Reset(); bRoom = false; break; }
			Todo.Add({ *Old, S }); Bytes += S.NumVerts * GMCFaceBytes; Free(*Old, Cleared); *Old = S; Tell(Key, Old); Moves.Pop();
		}
		if (!Todo.Num()) return bRoom;
		TSet<int32> Src, Dst; for (const FMove& M : Todo) { Src.Add(M.From.Pool); Dst.Add(M.To.Pool); } TArray<FRHITransitionInfo> A, B, C;
		for (const int32 i : Src) for (FRHIBuffer* X : { Pools[i]->Verts.GetReference(), Pools[i]->Clusters.GetReference() }) { A.Emplace(X, ERHIAccess::SRVMask, ERHIAccess::CopySrc); B.Emplace(X, ERHIAccess::CopySrc, ERHIAccess::SRVMask); }
		for (const int32 i : Dst) { A.Emplace(Pools[i]->Verts, ERHIAccess::SRVMask, ERHIAccess::CopyDest); B.Emplace(Pools[i]->Verts, ERHIAccess::CopyDest, ERHIAccess::SRVMask); A.Emplace(Pools[i]->Clusters, ERHIAccess::SRVMask, ERHIAccess::CopyDest); B.Emplace(Pools[i]->Clusters, ERHIAccess::CopyDest, ERHIAccess::UAVCompute); C.Emplace(Pools[i]->Clusters, ERHIAccess::UAVCompute, ERHIAccess::SRVMask); }
		R.Transition(A);
		for (const FMove& M : Todo) { R.CopyBufferRegion(Pools[M.To.Pool]->Verts, (uint64)M.To.Verts * GMCFaceBytes, Pools[M.From.Pool]->Verts, (uint64)M.From.Verts * GMCFaceBytes, (uint64)M.To.NumVerts * GMCFaceBytes); R.CopyBufferRegion(Pools[M.To.Pool]->Clusters, (uint64)M.To.Clusters * 32, Pools[M.From.Pool]->Clusters, (uint64)M.From.Clusters * 32, (uint64)M.To.NumClusters * 32); }
		R.Transition(B); TShaderMapRef<FMCTerrainRebaseCS> Shader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
		for (const FMove& M : Todo) { FMCTerrainRebaseCS::FParameters P; P.RWClusters = Pools[M.To.Pool]->ClustersUAV; P.RebaseFirst = M.To.Clusters; P.RebaseCount = M.To.NumClusters; P.RebaseDelta = (uint32)(M.To.Verts - M.From.Verts); FComputeShaderUtils::Dispatch(R, Shader, P, FIntVector(FMath::DivideAndRoundUp(M.To.NumClusters, 64), 1, 1)); }
		R.Transition(C); return bRoom;
	}
	// Takes a place in block i. A block with too little room, or one that has just refused as much or less, is not asked again: before, all blocks were asked twice for every column, up to 7 ms in a picture while flying
	bool TryTake(int32 i, FSlot& S)
	{
		FMCTerrainPool& P = *Pools[i]; if ((int64)P.Room - P.UsedVerts < S.NumVerts || (P.TightAt == GFrameNumberRenderThread && S.NumVerts >= P.Tight)) return false;
		const int32 V = P.VertSpans.Allocate(S.NumVerts), C = P.ClusterSpans.Allocate(S.NumClusters); if (V + S.NumVerts > (int32)P.Room || C + S.NumClusters > GMCPoolClusters) { P.VertSpans.Free(V, S.NumVerts); P.ClusterSpans.Free(C, S.NumClusters); P.TightAt = GFrameNumberRenderThread; P.Tight = S.NumVerts; return false; } // the allocator grows without an end: what lies past the block is given back
		S.Pool = i; S.Verts = V; S.Clusters = C; MCFaces::Uses(S.Half, 1); ++P.Live; P.UsedVerts += S.NumVerts; SumVerts += S.NumVerts; SumClusters += S.NumClusters; return true;
	}
	bool Find(FSlot& S) { for (int32 i = 0; i < Pools.Num(); ++i) if (Pools[i] && !Pools[i]->bClosed && TryTake(i, S)) return true; return false; }
};

int32 FMCTerrainPart::NumPools() const { const auto S = Of.Pin(); return S ? S->NumPools() : 0; }
bool FMCTerrainPart::Pool(int32 i, FRHIBuffer*& V, FRHIBuffer*& C, FRHIShaderResourceView*& SRV) const { const auto S = Of.Pin(); return S && S->Pool(i, V, C, SRV); }

// ---- vertex factory ----
struct FMCTerrainUserData : public FOneFrameResource { FRHIShaderResourceView* Verts = nullptr; FRHIShaderResourceView* Clusters = nullptr; FRHIShaderResourceView* Visible = nullptr; FRHIShaderResourceView* Shapes = nullptr; FRHIShaderResourceView* Shades = nullptr; FRHIShaderResourceView* Hues = nullptr; FVector4f Atlas; FIntVector Origin; FVector2f Fade; FRHIShaderResourceView* Blocks[GMCSortPools * 2] = {}; FIntVector Eye = FIntVector::ZeroValue; uint32 Kinds = 0; }; // the last three: only the sorted factory
static double MCTerrain_Clock0() { static const double T = FPlatformTime::Seconds(); return T; } // floats count seconds from here

class FMCTerrainVertexFactory : public FVertexFactory
{
	DECLARE_VERTEX_FACTORY_TYPE(FMCTerrainVertexFactory);
public:
	explicit FMCTerrainVertexFactory(ERHIFeatureLevel::Type L) : FVertexFactory(L) {}
	virtual void InitRHI(FRHICommandListBase&) override
	{
		FVertexStream None; None.VertexBuffer = nullptr; None.Stride = 0; None.Offset = 0; None.VertexStreamUsage = EVertexStreamUsage::ManualFetch; check(Streams.Num() == 0); Streams.Add(None);
		FVertexDeclarationElementList Elements; InitDeclaration(Elements);
	}
	// bUsedWithVirtualHeightfieldMesh is the mark of our terrain material: the engine plugin of that name is not used here, and no other material has to be compiled for this factory
	static bool ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5) && ((P.MaterialParameters.MaterialDomain == MD_Surface && P.MaterialParameters.bIsUsedWithVirtualHeightfieldMesh) || P.MaterialParameters.bIsSpecialEngineMaterial); }
	static void ModifyCompilationEnvironment(const FVertexFactoryShaderPermutationParameters&, FShaderCompilerEnvironment& E) { E.SetDefine(TEXT("VF_MC_TERRAIN"), 1); E.SetDefine(TEXT("MC_SORTED"), 0); }
	static void ValidateCompiledResult(const FVertexFactoryType*, EShaderPlatform, const FShaderParameterMap&, TArray<FString>&) {}
};

class FMCTerrainSortedVertexFactory : public FMCTerrainVertexFactory // water and glass from far to near, out of all memory blocks in one draw
{
	DECLARE_VERTEX_FACTORY_TYPE(FMCTerrainSortedVertexFactory);
public:
	explicit FMCTerrainSortedVertexFactory(ERHIFeatureLevel::Type L) : FMCTerrainVertexFactory(L) {}
	static bool ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& P) { return FMCTerrainVertexFactory::ShouldCompilePermutation(P) && (IsTranslucentBlendMode(P.MaterialParameters.BlendMode) || P.MaterialParameters.bIsSpecialEngineMaterial); }
	static void ModifyCompilationEnvironment(const FVertexFactoryShaderPermutationParameters&, FShaderCompilerEnvironment& E) { E.SetDefine(TEXT("VF_MC_TERRAIN"), 1); E.SetDefine(TEXT("MC_SORTED"), 1); }
};

class FMCTerrainVFParameters : public FVertexFactoryShaderParameters
{
	DECLARE_TYPE_LAYOUT(FMCTerrainVFParameters, NonVirtual);
public:
	void Bind(const FShaderParameterMap& M) { Vertices.Bind(M, TEXT("TerrainVertices")); Clusters.Bind(M, TEXT("TerrainClusters")); Shapes.Bind(M, TEXT("TerrainShapes")); Shades.Bind(M, TEXT("TerrainShades")); Hues.Bind(M, TEXT("TerrainHues")); Visible.Bind(M, TEXT("TerrainVisible")); Atlas.Bind(M, TEXT("TerrainAtlas")); Origin.Bind(M, TEXT("TerrainOrigin")); Fade.Bind(M, TEXT("TerrainFade")); for (int32 i = 0; i < GMCSortPools; ++i) { Blocks[i].Bind(M, *FString::Printf(TEXT("TerrainVertices%d"), i)); Blocks[i + GMCSortPools].Bind(M, *FString::Printf(TEXT("TerrainClusters%d"), i)); } Eye.Bind(M, TEXT("TerrainEye")); Kinds.Bind(M, TEXT("TerrainKinds")); }
	void GetElementShaderBindings(const FSceneInterface*, const FSceneView*, const FMeshMaterialShader*, const EVertexInputStreamType, ERHIFeatureLevel::Type, const FVertexFactory*, const FMeshBatchElement& E, FMeshDrawSingleShaderBindings& B, FVertexInputStreamArray&) const
	{
		const FMCTerrainUserData* D = (const FMCTerrainUserData*)E.UserData; B.Add(Vertices, D->Verts); B.Add(Clusters, D->Clusters); B.Add(Shapes, D->Shapes); B.Add(Shades, D->Shades); B.Add(Hues, D->Hues); B.Add(Visible, D->Visible); B.Add(Atlas, D->Atlas); B.Add(Origin, D->Origin); B.Add(Fade, D->Fade); for (int32 i = 0; i < GMCSortPools * 2; ++i) B.Add(Blocks[i], D->Blocks[i]); B.Add(Eye, D->Eye); B.Add(Kinds, D->Kinds);
	}
private:
	LAYOUT_FIELD(FShaderResourceParameter, Vertices); LAYOUT_FIELD(FShaderResourceParameter, Clusters); LAYOUT_FIELD(FShaderResourceParameter, Shapes); LAYOUT_FIELD(FShaderResourceParameter, Shades); LAYOUT_FIELD(FShaderResourceParameter, Hues); LAYOUT_FIELD(FShaderResourceParameter, Visible); LAYOUT_FIELD(FShaderParameter, Atlas); LAYOUT_FIELD(FShaderParameter, Origin); LAYOUT_FIELD(FShaderParameter, Fade); LAYOUT_ARRAY(FShaderResourceParameter, Blocks, GMCSortPools * 2); LAYOUT_FIELD(FShaderParameter, Eye); LAYOUT_FIELD(FShaderParameter, Kinds);
};
IMPLEMENT_TYPE_LAYOUT(FMCTerrainVFParameters);
IMPLEMENT_VERTEX_FACTORY_PARAMETER_TYPE(FMCTerrainVertexFactory, SF_Vertex, FMCTerrainVFParameters);
IMPLEMENT_VERTEX_FACTORY_TYPE(FMCTerrainVertexFactory, "/MCTerrain/MCTerrainVertexFactory.ush", EVertexFactoryFlags::UsedWithMaterials | EVertexFactoryFlags::SupportsDynamicLighting);
IMPLEMENT_VERTEX_FACTORY_PARAMETER_TYPE(FMCTerrainSortedVertexFactory, SF_Vertex, FMCTerrainVFParameters);
IMPLEMENT_VERTEX_FACTORY_TYPE(FMCTerrainSortedVertexFactory, "/MCTerrain/MCTerrainVertexFactory.ush", EVertexFactoryFlags::UsedWithMaterials | EVertexFactoryFlags::SupportsDynamicLighting);

class FMCTerrainIndexBuffer : public FIndexBuffer
{
public:
	virtual void InitRHI(FRHICommandListBase& R) override
	{
		TArray<uint16> I; for (int32 q = 0; q < GMCQuads; ++q) for (const int32 c : { 0, 1, 2, 0, 2, 3 }) I.Add((uint16)(q * 4 + c));
		IndexBufferRHI = UE::RHIResourceUtils::CreateIndexBufferFromArray(R, TEXT("MCTerrain.Indices"), EBufferUsageFlags::Static, MakeConstArrayView(I));
	}
};
static TGlobalResource<FMCTerrainIndexBuffer> GMCTerrainIndices;

// ---- the work of a frame: asked for while the views are set up, done before anything is drawn ----
struct FMCTerrainWork { TSharedPtr<FMCTerrainScene, ESPMode::ThreadSafe> Scene; FVector Place; FVector3f Camera; FVector4f Planes[5]; int32 Kinds = 0; bool bSorted = false; };
static TArray<FMCTerrainWork> GMCTerrainWork; static FCriticalSection GMCTerrainWorkLock;
struct FMCTerrainShadowWork { TSharedPtr<FMCTerrainScene, ESPMode::ThreadSafe> Scene; FVector3f Camera, Light; FVector4f Planes[16]; int32 NumPlanes = 0, List = 0; FMCTerrainShadowWork() { for (FVector4f& P : Planes) P = FVector4f(0, 0, 0, 1e9f); } };
static TArray<FMCTerrainShadowWork> GMCTerrainShadowWork; // the same lock
static FMCTerrainWork MCTerrain_Ask(const TSharedPtr<FMCTerrainScene, ESPMode::ThreadSafe>& Data, const FVector& O, const FVector& Cam, const FMatrix& M, int32 Kinds, bool bSorted) // what a view needs from the culling pass
{
	FMCTerrainWork W; W.Scene = Data; W.Place = O; W.Kinds = Kinds; W.bSorted = bSorted; W.Camera = FVector3f((Cam.X - O.X) / 100.0, (Cam.Z - O.Z) / 100.0, (Cam.Y - O.Y) / 100.0);
	FPlane P; const auto Put = [&W](int32 i, const FPlane& Q) { const double L = FVector(Q).Size(); W.Planes[i] = L > 0 ? FVector4f(FVector4(-Q.X / L, -Q.Z / L, -Q.Y / L, Q.W / L / 100.0)) : FVector4f(0, 0, 0, 1e9f); }; // the engine's planes point out
	const bool bOk[5] = { M.GetFrustumLeftPlane(P) && (Put(0, P), true), M.GetFrustumRightPlane(P) && (Put(1, P), true), M.GetFrustumBottomPlane(P) && (Put(2, P), true), M.GetFrustumTopPlane(P) && (Put(3, P), true), false }; for (int32 i = 0; i < 5; ++i) if (!bOk[i]) W.Planes[i] = FVector4f(0, 0, 0, 1e9f);
	{ FScopeLock Lock(&GMCTerrainWorkLock); if (GMCTerrainWork.Num() < 8) GMCTerrainWork.Add(W); }
	return W;
}

// The realistic look only: what each shadow cascade sees, in lists of its own.
void FMCTerrainViewExtension::PreRenderBasePass_RenderThread(FRDGBuilder& G, bool)
{
	// What the cascades see is asked for by tasks of the engine that may still be running while the passes are set up: taken here, now and then a cascade was missing for one picture and its shadows flickered (found on 2026-12-27). When the pass runs all of them are done.
	if (!GMCTerrainLit) return; AddPass(G, RDG_EVENT_NAME("MCTerrainShadowCull"), [](FRHICommandListImmediate& R)
	{
		TArray<FMCTerrainShadowWork> Work; { FScopeLock Lock(&GMCTerrainWorkLock); Work = MoveTemp(GMCTerrainShadowWork); GMCTerrainShadowWork.Reset(); } if (!Work.Num()) return;
		const FGlobalShaderMap* Map = GetGlobalShaderMap(GMaxRHIFeatureLevel); TShaderMapRef<FMCTerrainInitCS> Init(Map); TShaderMapRef<FMCTerrainCullCS> Cull(Map); TShaderMapRef<FMCTerrainClampCS> Clamp(Map);
		TArray<FRHITransitionInfo> Before, Between, After; const auto Each = [&Work](auto Do) { for (const FMCTerrainShadowWork& W : Work) for (const auto& Pool : W.Scene->Pools) if (Pool && Pool->Shadow.IsValidIndex(W.List)) Do(W, *Pool, Pool->Shadow[W.List]); };
		Each([&](const FMCTerrainShadowWork&, FMCTerrainPool&, FMCTerrainList& L) { Before.Emplace(L.Visible, ERHIAccess::SRVMask, ERHIAccess::UAVCompute); Before.Emplace(L.Args, ERHIAccess::IndirectArgs, ERHIAccess::UAVCompute); Between.Emplace(L.Args, ERHIAccess::UAVCompute, ERHIAccess::UAVCompute); After.Emplace(L.Visible, ERHIAccess::UAVCompute, ERHIAccess::SRVMask); After.Emplace(L.Args, ERHIAccess::UAVCompute, ERHIAccess::IndirectArgs); });
		const auto Fill = [](const FMCTerrainShadowWork& W, FMCTerrainPool& Pool, FMCTerrainList& L)
		{
			FMCTerrainCullBase::FParameters P; P.Clusters = Pool.ClustersSRV; P.RWVisible = L.VisibleUAV; P.RWArgs = L.ArgsUAV; P.RWClampArgs = L.ArgsUAV; P.NumClusters = FMath::Min(Pool.ClusterSpans.GetMaxSize(), GMCPoolClusters); P.MaxVisible = GMCMaxVisible; P.bOcclusion = 0; P.Kinds = 0; P.bShadow = 1; P.LightDir = W.Light;
			P.CameraBlocks = W.Camera; P.OriginSection = W.Scene->Origin; for (int32 i = 0; i < 16; ++i) P.Planes[i] = W.Planes[i]; P.LodFar = CVarLodFar.GetValueOnRenderThread() * 16.0f; P.DrawDistance = 1e9f; P.Hzb = GBlackTexture->TextureRHI.GetReference(); P.PrevToClip = FMatrix44f::Identity; P.HzbSize = FVector2f(1, 1); P.PrevCamera = FVector3f::ZeroVector; return P;
		};
		R.Transition(Before); // all cascades side by side: the barriers are for the whole pass, not for each cascade
		R.BeginUAVOverlap(); Each([&](const FMCTerrainShadowWork& W, FMCTerrainPool& Pool, FMCTerrainList& L) { FComputeShaderUtils::Dispatch(R, Init, Fill(W, Pool, L), FIntVector(1, 1, 1)); }); R.EndUAVOverlap(); R.Transition(Between);
		R.BeginUAVOverlap(); Each([&](const FMCTerrainShadowWork& W, FMCTerrainPool& Pool, FMCTerrainList& L) { const auto P = Fill(W, Pool, L); FComputeShaderUtils::Dispatch(R, Cull, P, FIntVector(FMath::Max(1u, FMath::DivideAndRoundUp(P.NumClusters, 64u)), 1, 1)); }); R.EndUAVOverlap(); R.Transition(Between);
		R.BeginUAVOverlap(); Each([&](const FMCTerrainShadowWork& W, FMCTerrainPool& Pool, FMCTerrainList& L) { FComputeShaderUtils::Dispatch(R, Clamp, Fill(W, Pool, L), FIntVector(1, 1, 1)); }); R.EndUAVOverlap(); R.Transition(After);
	});
}

static void MCTerrain_BeforeRender(FRDGBuilder& G)
{
	TArray<FMCTerrainWork> Work; { FScopeLock Lock(&GMCTerrainWorkLock); Work = MoveTemp(GMCTerrainWork); GMCTerrainWork.Reset(); } if (!Work.Num()) return;
	// Seen is copied now: when the pass runs, the end of this frame has been set up as well and GMCTerrainSeen is already the new picture
	AddPass(G, RDG_EVENT_NAME("MCTerrainCull"), [Work = MoveTemp(Work), Seen = GMCTerrainSeen](FRHICommandListImmediate& R)
	{
		const FGlobalShaderMap* Map = GetGlobalShaderMap(GMaxRHIFeatureLevel); TShaderMapRef<FMCTerrainInitCS> Init(Map); TShaderMapRef<FMCTerrainCullCS> Cull(Map); TShaderMapRef<FMCTerrainClampCS> Clamp(Map);
		const auto Fill = [&Seen](const FMCTerrainWork& W, FMCTerrainPool& Pool)
		{
			FMCTerrainCullBase::FParameters P; P.Clusters = Pool.ClustersSRV; P.NumClusters = FMath::Min(Pool.ClusterSpans.GetMaxSize(), GMCPoolClusters); P.MaxVisible = GMCMaxVisible; const bool bSeen = CVarMCTerrainOcclusion.GetValueOnRenderThread() && Seen.Hzb && GFrameNumberRenderThread - Seen.Frame <= 1; P.bOcclusion = bSeen ? 1 : 0; P.Kinds = (uint32)W.Kinds;
			// the planes in two loops: of "i < 5 ? W.Planes[i] : FVector4f(..)" MSVC 14.52 made wrong code, the X of the plane before (2026-12-26), and chunks were missing
			P.CameraBlocks = W.Camera; P.OriginSection = W.Scene->Origin; for (int32 i = 0; i < 5; ++i) P.Planes[i] = W.Planes[i]; for (int32 i = 5; i < 16; ++i) P.Planes[i] = FVector4f(0, 0, 0, 1e9f); P.bShadow = 0; P.LightDir = FVector3f::ZeroVector; P.LodFar = CVarLodFar.GetValueOnRenderThread() * 16.0f; P.DrawDistance = W.Scene->Distance; P.Hzb = bSeen ? Seen.Hzb->GetRHI() : GBlackTexture->TextureRHI.GetReference(); P.PrevToClip = FMatrix44f(FScaleMatrix(100.0) * Seen.ToClip); P.HzbSize = FVector2f(Seen.Size); const FVector Was = (Seen.Camera - W.Place) / 100.0; P.PrevCamera = FVector3f((float)Was.X, (float)Was.Z, (float)Was.Y);
			return P;
		};
		for (const FMCTerrainWork& W : Work) if (W.bSorted && W.Scene->Sorter && W.Scene->Pools.Num())
		{
			FMCTerrainSorter& S = *W.Scene->Sorter; FMCTerrainSortBase::FParameters Q; bool bFirst = true;
			const auto Again = [&R](std::initializer_list<FRHIBuffer*> Bs) { TArray<FRHITransitionInfo, TInlineAllocator<4>> T; for (FRHIBuffer* B : Bs) T.Emplace(B, ERHIAccess::UAVCompute, ERHIAccess::UAVCompute); R.Transition(T); };
			const auto Go = [&](const auto& Shader, int32 Groups) { FComputeShaderUtils::Dispatch(R, Shader, Q, FIntVector(Groups, 1, 1)); };
			R.Transition({ FRHITransitionInfo(S.Visible, ERHIAccess::SRVMask, ERHIAccess::UAVCompute), FRHITransitionInfo(S.Args, ERHIAccess::IndirectArgs, ERHIAccess::UAVCompute), FRHITransitionInfo(S.Groups, ERHIAccess::IndirectArgs, ERHIAccess::UAVCompute) });
			for (int32 i = 0; i < W.Scene->Pools.Num() && i < GMCSortPools; ++i) if (FMCTerrainPool* Pool = W.Scene->Pools[i].Get())
			{
				Q.Cull = Fill(W, *Pool); Q.Cull.RWVisible = S.VisibleUAV; Q.Cull.RWArgs = S.ArgsUAV; Q.Cull.RWClampArgs = S.ArgsUAV; Q.RWCount = S.CountUAV; Q.RWSum = S.SumUAV; Q.RWFound = S.FoundUAV; Q.RWGroups = S.GroupsUAV; Q.PoolBits = (uint32)i << 28; Q.CameraCell = FIntVector(FMath::FloorToInt32(W.Camera.X), FMath::FloorToInt32(W.Camera.Y), FMath::FloorToInt32(W.Camera.Z));
				if (bFirst) { bFirst = false; Go(TShaderMapRef<FMCSortClearCS>(Map), GMCSortKeys / 64); } Again({ S.Count, S.Groups, S.Found }); Go(TShaderMapRef<FMCSortFindCS>(Map), FMath::Max(1u, FMath::DivideAndRoundUp(Q.Cull.NumClusters, 64u)));
			}
			if (!bFirst)
			{
				Again({ S.Count, S.Groups, S.Found }); Go(TShaderMapRef<FMCSortSumCS>(Map), GMCSortKeys / 256); Again({ S.Sum }); Go(TShaderMapRef<FMCSortRunCS>(Map), 1); Again({ S.Sum, S.Groups }); Go(TShaderMapRef<FMCSortPlacesCS>(Map), GMCSortKeys / 256); Again({ S.Count });
				R.Transition({ FRHITransitionInfo(S.Groups, ERHIAccess::UAVCompute, ERHIAccess::IndirectArgs), FRHITransitionInfo(S.Args, ERHIAccess::UAVCompute, ERHIAccess::UAVCompute) }); FComputeShaderUtils::DispatchIndirect(R, TShaderMapRef<FMCSortPutCS>(Map), Q, S.Groups, 0); R.Transition(FRHITransitionInfo(S.Groups, ERHIAccess::IndirectArgs, ERHIAccess::UAVCompute));
				if (S.Asked && S.Asked->IsReady()) { if (const uint32* D = (const uint32*)S.Asked->Lock(20)) S.Drawn = (int32)D[1]; S.Asked->Unlock(); S.Asked.Reset(); }
				if (!S.Asked) { R.Transition(FRHITransitionInfo(S.Args, ERHIAccess::UAVCompute, ERHIAccess::CopySrc)); S.Asked = MakeUnique<FRHIGPUBufferReadback>(TEXT("MCTerrain.Drawn")); S.Asked->EnqueueCopy(R, S.Args, 20); R.Transition(FRHITransitionInfo(S.Args, ERHIAccess::CopySrc, ERHIAccess::UAVCompute)); }
			}
			R.Transition({ FRHITransitionInfo(S.Visible, ERHIAccess::UAVCompute, ERHIAccess::SRVMask), FRHITransitionInfo(S.Args, ERHIAccess::UAVCompute, ERHIAccess::IndirectArgs), FRHITransitionInfo(S.Groups, ERHIAccess::UAVCompute, ERHIAccess::IndirectArgs) });
		}
		for (const FMCTerrainWork& W : Work) if (!W.bSorted) for (const auto& Pool : W.Scene->Pools) if (Pool)
		{
			FMCTerrainCullBase::FParameters P = Fill(W, *Pool); P.RWVisible = Pool->VisibleUAV; P.RWArgs = Pool->ArgsUAV; P.RWClampArgs = Pool->ArgsUAV;
			R.Transition({ FRHITransitionInfo(Pool->Visible, ERHIAccess::SRVMask, ERHIAccess::UAVCompute), FRHITransitionInfo(Pool->Args, ERHIAccess::IndirectArgs, ERHIAccess::UAVCompute) });
			FComputeShaderUtils::Dispatch(R, Init, P, FIntVector(1, 1, 1)); R.Transition(FRHITransitionInfo(Pool->ArgsUAV, ERHIAccess::UAVCompute, ERHIAccess::UAVCompute));
			FComputeShaderUtils::Dispatch(R, Cull, P, FIntVector(FMath::Max(1u, FMath::DivideAndRoundUp(P.NumClusters, 64u)), 1, 1)); R.Transition(FRHITransitionInfo(Pool->ArgsUAV, ERHIAccess::UAVCompute, ERHIAccess::UAVCompute));
			FComputeShaderUtils::Dispatch(R, Clamp, P, FIntVector(1, 1, 1));
			if (Pool->Asked && Pool->Asked->IsReady()) { if (const uint32* D = (const uint32*)Pool->Asked->Lock(20)) Pool->Drawn = (int32)D[1]; Pool->Asked->Unlock(); Pool->Asked.Reset(); }
			if (!Pool->Asked) { R.Transition(FRHITransitionInfo(Pool->Args, ERHIAccess::UAVCompute, ERHIAccess::CopySrc)); Pool->Asked = MakeUnique<FRHIGPUBufferReadback>(TEXT("MCTerrain.Drawn")); Pool->Asked->EnqueueCopy(R, Pool->Args, 20); R.Transition(FRHITransitionInfo(Pool->Args, ERHIAccess::CopySrc, ERHIAccess::UAVCompute)); }
			R.Transition({ FRHITransitionInfo(Pool->Visible, ERHIAccess::UAVCompute, ERHIAccess::SRVMask), FRHITransitionInfo(Pool->Args, ERHIAccess::UAVCompute, ERHIAccess::IndirectArgs) });
		}
		for (const FMCTerrainWork& W : Work) { int32 N = 0; if (W.bSorted) N = W.Scene->Sorter ? W.Scene->Sorter->Drawn : 0; else for (const auto& Pool : W.Scene->Pools) if (Pool) N += Pool->Drawn; FScopeLock Lock(&W.Scene->StatLock); W.Scene->DrawnNow = N; }
		static int32 Told = 0; if (Told++ % 400 == 0) UE_LOG(LogMCTerrain, Verbose, TEXT("seen %d frame %u of %u size %d"), Seen.Hzb ? 1 : 0, Seen.Frame, GFrameNumberRenderThread, Seen.Size.X);
	});
}

// ---- Performance Mode (MCPlain.cpp): the same lists, without Unreal's scene ----
void MCTerrain_PlainCull(FRDGBuilder& G, const FMCPlainFrame& F) { for (const FMCPlainBlocks& B : F.Blocks) MCTerrain_Ask(B.Scene, B.Place, F.Eye, F.ToClip, B.Kinds, B.bSorted); MCTerrain_BeforeRender(G); }
void MCTerrain_PlainDepth(FRDGBuilder& G, FRDGTextureRef Depth, const FMCPlainFrame& F) { FMCTerrainViewExtension::Take(G, FIntRect(FIntPoint::ZeroValue, F.Size), F.ToClip, F.Eye, Depth); }
FRHIBuffer* MCTerrain_Indices() { return GMCTerrainIndices.IndexBufferRHI; }
void MCTerrain_PlainList(const FMCPlainBlocks& B, const FVector& Eye, TArray<FMCPlainTerrain>& Out)
{
	const FMCTerrainScene& S = *B.Scene; if (!MCFaces::Shapes()) return; FMCPlainTerrain T; const FVector Cam = (Eye - B.Place) / 100.0; T.Camera = FVector3f((float)Cam.X, (float)Cam.Z, (float)Cam.Y); T.Eye = FIntVector(FMath::FloorToInt32(T.Camera.X), FMath::FloorToInt32(T.Camera.Y), FMath::FloorToInt32(T.Camera.Z));
	T.Atlas = S.Atlas; T.Origin = S.Origin; T.Fade = FVector2f((float)(FPlatformTime::Seconds() - MCTerrain_Clock0()), S.FadeSeconds); T.Kinds = (uint32)B.Kinds; T.bSorted = B.bSorted; int32 Any = -1; for (int32 i = 0; i < S.Pools.Num(); ++i) if (S.Pools[i]) Any = i; if (Any < 0) return;
	for (int32 i = 0; i < GMCSortPools; ++i) { const FMCTerrainPool& P = *S.Pools[S.Pools.IsValidIndex(i) && S.Pools[i] ? i : Any]; T.Blocks[i] = P.VertsSRV; T.Blocks[i + GMCSortPools] = P.ClustersSRV; }
	if (B.bSorted) { if (S.Sorter) { T.Visible = S.Sorter->VisibleSRV; T.Args = S.Sorter->Args; Out.Add(T); } return; }
	for (const auto& P : S.Pools) if (P) { T.Verts = P->VertsSRV; T.Clusters = P->ClustersSRV; T.Visible = P->VisibleSRV; T.Args = P->Args; Out.Add(T); }
}

class FMCTerrainProxy final : public FPrimitiveSceneProxy
{
public:
	FMCTerrainProxy(const UMCTerrainGpuComponent* C, const TSharedPtr<FMCTerrainScene, ESPMode::ThreadSafe>& InScene, UMaterialInterface* M, int32 InKinds, bool bInSorted) : FPrimitiveSceneProxy(C, TEXT("MCTerrain")), Data(InScene), Factory(GetScene().GetFeatureLevel()), Sorted(GetScene().GetFeatureLevel()), Kinds(InKinds), bSorted(bInSorted), Material(M->GetRenderProxy()), Relevance(M->GetRelevance_Concurrent(GetScene().GetShaderPlatform()))
	{
		bAlwaysHasVelocity = C->CastShadow && Relevance.bUsesWorldPositionOffset; // only the realistic look casts shadows. A material with a vertex offset (swaying leaves) is left out of the ordinary depth pass, the velocity pass draws it: without this the whole terrain is missing
		static bool bHooked = false; if (!bHooked && GEngine) { bHooked = true; GMCTerrainExtension = FSceneViewExtensions::NewExtension<FMCTerrainViewExtension>(); GEngine->GetPreRenderDelegateEx().AddStatic(&MCTerrain_BeforeRender); }
	}
	virtual void CreateRenderThreadResources(FRHICommandListBase& R) override { Factory.InitResource(R); if (bSorted) Sorted.InitResource(R); }
	virtual void DestroyRenderThreadResources() override { Factory.ReleaseResource(); if (bSorted) Sorted.ReleaseResource(); }
	virtual SIZE_T GetTypeHash() const override { static size_t U; return reinterpret_cast<size_t>(&U); }
	virtual uint32 GetMemoryFootprint() const override { return sizeof(*this); }
	virtual bool CanBeOccluded() const override { return false; }
	virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* V) const override
	{
		FPrimitiveViewRelevance R; R.bDrawRelevance = IsShown(V); R.bShadowRelevance = Data->bLit && !Kinds && IsShadowCast(V); R.bDynamicRelevance = true; R.bRenderInMainPass = ShouldRenderInMainPass(); R.bRenderCustomDepth = ShouldRenderCustomDepth(); Relevance.SetPrimitiveViewRelevance(R); R.bVelocityRelevance = DrawsVelocity() && R.bOpaque && R.bRenderInMainPass; return R;
	}
	virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& Family, uint32 Visibility, FMeshElementCollector& Collector) const override
	{
		for (int32 v = 0; v < Views.Num(); ++v) if (Visibility & (1 << v))
		{
			const FSceneView& V = *Views[v]; if (const FConvexVolume* Hull = V.GetDynamicMeshElementsShadowCullFrustum()) { ShadowElements(v, V, *Hull, Collector); continue; }
			const FMCTerrainWork W = MCTerrain_Ask(Data, GetLocalToWorld().GetOrigin(), V.ViewMatrices.GetViewOrigin(), V.ViewMatrices.GetTranslatedViewProjectionMatrix(), Kinds, bSorted);
			if (bSorted)
			{
				int32 Any = -1; for (int32 i = 0; i < Data->Pools.Num() && i < GMCSortPools; ++i) if (Data->Pools[i]) Any = i; if (Any < 0) continue; if (!Data->Sorter) continue; const FMCTerrainSorter& S = *Data->Sorter;
				FMeshBatch& B = Collector.AllocateMesh(); B.VertexFactory = &Sorted; B.MaterialRenderProxy = Material; B.ReverseCulling = IsLocalToWorldDeterminantNegative(); B.Type = PT_TriangleList; B.DepthPriorityGroup = SDPG_World; B.bCanApplyViewModeOverrides = true; B.bWireframe = Family.EngineShowFlags.Wireframe; B.CastShadow = false; B.bUseForDepthPass = true;
				FMeshBatchElement& E = B.Elements[0]; E.IndexBuffer = &GMCTerrainIndices; E.IndirectArgsBuffer = S.Args; E.IndirectArgsOffset = 0; E.FirstIndex = 0; E.NumPrimitives = 0; E.MinVertexIndex = 0; E.MaxVertexIndex = 0; E.PrimitiveIdMode = PrimID_ForceZero; E.PrimitiveUniformBuffer = GetUniformBuffer();
				FMCTerrainUserData& U = Collector.AllocateOneFrameResource<FMCTerrainUserData>(); U.Shapes = MCFaces::Shapes(); U.Shades = MCFaces::Shades(); U.Hues = MCFaces::Hues(); U.Visible = S.VisibleSRV; U.Atlas = Data->Atlas; U.Origin = Data->Origin; U.Fade = FVector2f((float)(FPlatformTime::Seconds() - MCTerrain_Clock0()), Data->FadeSeconds); U.Kinds = (uint32)Kinds; U.Eye = FIntVector(FMath::FloorToInt32(W.Camera.X), FMath::FloorToInt32(W.Camera.Y), FMath::FloorToInt32(W.Camera.Z));
				for (int32 i = 0; i < GMCSortPools; ++i) { const FMCTerrainPool& P2 = *Data->Pools[Data->Pools.IsValidIndex(i) && Data->Pools[i] ? i : Any]; U.Blocks[i] = P2.VertsSRV; U.Blocks[i + GMCSortPools] = P2.ClustersSRV; } E.UserData = &U; Collector.AddMesh(v, B); continue;
			}
			for (const auto& Pool : Data->Pools) if (Pool)
			{
				FMeshBatch& B = Collector.AllocateMesh(); B.VertexFactory = &Factory; B.MaterialRenderProxy = Material; B.ReverseCulling = IsLocalToWorldDeterminantNegative(); B.Type = PT_TriangleList; B.DepthPriorityGroup = SDPG_World; B.bCanApplyViewModeOverrides = true; B.bWireframe = Family.EngineShowFlags.Wireframe; B.CastShadow = false; B.bUseForDepthPass = true;
				FMeshBatchElement& E = B.Elements[0]; E.IndexBuffer = &GMCTerrainIndices; E.IndirectArgsBuffer = Pool->Args; E.IndirectArgsOffset = 0; E.FirstIndex = 0; E.NumPrimitives = 0; E.MinVertexIndex = 0; E.MaxVertexIndex = 0; E.PrimitiveIdMode = PrimID_ForceZero; E.PrimitiveUniformBuffer = GetUniformBuffer();
				FMCTerrainUserData& U = Collector.AllocateOneFrameResource<FMCTerrainUserData>(); U.Shapes = MCFaces::Shapes(); U.Shades = MCFaces::Shades(); U.Hues = MCFaces::Hues(); U.Verts = Pool->VertsSRV; U.Clusters = Pool->ClustersSRV; U.Visible = Pool->VisibleSRV; U.Atlas = Data->Atlas; U.Origin = Data->Origin; U.Fade = FVector2f((float)(FPlatformTime::Seconds() - MCTerrain_Clock0()), Data->FadeSeconds); E.UserData = &U; Collector.AddMesh(v, B);
			}
		}
	}
private:
	void ShadowElements(int32 v, const FSceneView& V, const FConvexVolume& Hull, FMeshElementCollector& Collector) const // one shadow cascade; the culling of it is asked for here and done in PreRenderBasePass_RenderThread
	{
		if (!Data->bLit || Kinds) return; FMCTerrainShadowWork W; W.Scene = Data; const FVector O = GetLocalToWorld().GetOrigin() + V.GetPreShadowTranslation(); W.Camera = FVector3f::ZeroVector; W.Light = Data->Light; // seen from the origin of the terrain
		for (const FPlane& P : Hull.Planes) { if (W.NumPlanes == 16) break; const FVector N(P); W.Planes[W.NumPlanes++] = FVector4f(FVector4(-N.X, -N.Z, -N.Y, (P.W - (N | O)) / 100.0)); } // the engine's planes point out
		{
			FScopeLock Lock(&GMCTerrainWorkLock); if (Data->ShadowFrame != GFrameNumberRenderThread) { Data->ShadowFrame = GFrameNumberRenderThread; Data->ShadowNext = 0; }
			if (Data->ShadowNext >= GMCShadowLists) return; W.List = Data->ShadowNext++; GMCTerrainShadowWork.Add(W);
		}
		for (const auto& Pool : Data->Pools) if (Pool && Pool->Shadow.IsValidIndex(W.List))
		{
			const FMCTerrainList& L = Pool->Shadow[W.List]; FMeshBatch& B = Collector.AllocateMesh(); B.VertexFactory = &Factory; B.MaterialRenderProxy = Material; B.ReverseCulling = IsLocalToWorldDeterminantNegative(); B.Type = PT_TriangleList; B.DepthPriorityGroup = SDPG_World; B.CastShadow = true; B.bUseForDepthPass = false; B.bUseForMaterial = false;
			FMeshBatchElement& E = B.Elements[0]; E.IndexBuffer = &GMCTerrainIndices; E.IndirectArgsBuffer = L.Args; E.IndirectArgsOffset = 0; E.FirstIndex = 0; E.NumPrimitives = 0; E.MinVertexIndex = 0; E.MaxVertexIndex = 0; E.PrimitiveIdMode = PrimID_ForceZero; E.PrimitiveUniformBuffer = GetUniformBuffer();
			FMCTerrainUserData& U = Collector.AllocateOneFrameResource<FMCTerrainUserData>(); U.Shapes = MCFaces::Shapes(); U.Shades = MCFaces::Shades(); U.Hues = MCFaces::Hues(); U.Verts = Pool->VertsSRV; U.Clusters = Pool->ClustersSRV; U.Visible = L.VisibleSRV; U.Atlas = Data->Atlas; U.Origin = Data->Origin; U.Fade = FVector2f((float)(FPlatformTime::Seconds() - MCTerrain_Clock0()), Data->FadeSeconds); E.UserData = &U; Collector.AddMesh(v, B);
		}
	}
	TSharedPtr<FMCTerrainScene, ESPMode::ThreadSafe> Data; FMCTerrainVertexFactory Factory; FMCTerrainSortedVertexFactory Sorted; int32 Kinds; bool bSorted; const FMaterialRenderProxy* Material; FMaterialRelevance Relevance;
};

// ---- the component, game thread ----
UMCTerrainGpuComponent::UMCTerrainGpuComponent() { PrimaryComponentTick.bCanEverTick = false; SetCollisionEnabled(ECollisionEnabled::NoCollision); CastShadow = false; bUseAsOccluder = false; Scene = MakeShared<FMCTerrainScene, ESPMode::ThreadSafe>(); }
void UMCTerrainGpuComponent::BeginDestroy() { ENQUEUE_RENDER_COMMAND(MCTerrainGone)([S = MoveTemp(Scene)](FRHICommandListImmediate&) {}); Scene.Reset(); Super::BeginDestroy(); }
void UMCTerrainGpuComponent::SetTerrainMaterial(UMaterialInterface* M, int32 W, int32 H)
{
	if (Material != M) { Material = M; MarkRenderStateDirty(); } ENQUEUE_RENDER_COMMAND(MCTerrainAtlas)([S = Scene, A = FVector4f(W, H, 1.0f / FMath::Max(W, 1), 1.0f / FMath::Max(H, 1))](FRHICommandListImmediate&) { S->Atlas = A; });
}
// Every change goes through the render thread; the upload itself is spread over the frames.
void UMCTerrainGpuComponent::SetColumn(int64 Key, TSharedPtr<FMCGpuColumn> C, double FadeStart) { if (C) { const float F = FadeStart < 0.0 ? -1.0f : FMath::Max(0.0f, (float)(FadeStart - MCTerrain_Clock0())); for (FMCGpuCluster& K : C->Clusters) FMemory::Memcpy(&K.B[2], &F, 4); } ENQUEUE_RENDER_COMMAND(MCTerrainColumn)([S = Scene, Key, C = MoveTemp(C)](FRHICommandListImmediate& R) mutable { S->Waiting.Add(Key, MoveTemp(C)); }); }
void UMCTerrainGpuComponent::RemoveColumn(int64 Key) { SetColumn(Key, nullptr); }
void UMCTerrainGpuComponent::Plain(FMCPlainFrame& F) const { if (Scene) F.Blocks.Add({ Scene, GetComponentLocation(), Kinds, bSorted }); }
void UMCTerrainGpuComponent::Clear() { ENQUEUE_RENDER_COMMAND(MCTerrainClear)([S = Scene](FRHICommandListImmediate&) { S->NewPools(); if (!S->Parts[0]) MCHeights_Clear(); S->Waiting.Reset(); S->Slots.Reset(); S->Wet.Reset(); S->Olds.Reset(); S->Held.Reset(); S->HeldVerts = 0; S->Counts.Reset(); for (const auto& P : S->Parts) if (P) { P->Slots.Reset(); P->Olds.Reset(); } S->Pools.Reset(); S->Moves.Reset(); S->SumVerts = 0; S->SumClusters = 0; S->bPoolsChanged = true; }); }
void UMCTerrainGpuComponent::SetDrawDistance(float B, float Fade) { ENQUEUE_RENDER_COMMAND(MCTerrainFar)([S = Scene, B, Fade](FRHICommandListImmediate& R) { S->Distance = B; S->FadeSeconds = Fade; if (!S->bPartner) S->Upload(R); if (S->Partner && CVarMCTerrainWater.GetValueOnRenderThread()) S->CheckWater(); }); } // called every frame: also the moment of the upload
void UMCTerrainGpuComponent::SetOrigin(FIntVector O) { ENQUEUE_RENDER_COMMAND(MCTerrainOrigin)([S = Scene, O](FRHICommandListImmediate&) { S->Origin = O; }); }
void UMCTerrainGpuComponent::SetPools(int32 Most, bool bClose) { ENQUEUE_RENDER_COMMAND(MCTerrainPools)([S = Scene, Most, bClose](FRHICommandListImmediate&) { S->MostPools = FMath::Max(1, Most); S->bCloseOne |= bClose; }); }
void UMCTerrainGpuComponent::Sorted(bool bWater, bool bGlass)
{
	const int32 K = (bWater ? 1 : 0) | (bGlass ? 2 : 0); if (bSorted && K == Kinds) return; if (!bSorted) { ENQUEUE_RENDER_COMMAND(MCTerrainParts)([S = Scene](FRHICommandListImmediate&) { for (auto& P : S->Parts) if (!P) { P = MakeShared<FMCTerrainPart, ESPMode::ThreadSafe>(); P->Of = S; } }); } bSorted = true; Kinds = K; MarkRenderStateDirty();
}
void UMCTerrainGpuComponent::WaterOf(UMCTerrainGpuComponent* Clear) { Scene = Clear->Scene; Kinds = 1; bSorted = false; MarkRenderStateDirty(); }
void UMCTerrainGpuComponent::Together(UMCTerrainGpuComponent* Clear) { ENQUEUE_RENDER_COMMAND(MCTerrainTogether)([S = Scene, O = Clear->Scene](FRHICommandListImmediate&) { S->Partner = O; O->bPartner = true; }); }
void UMCTerrainGpuComponent::SetLit(bool bLit, FVector Dir) { SetCastShadow(bLit); ENQUEUE_RENDER_COMMAND(MCTerrainLit)([S = Scene, bLit, L = FVector3f(Dir.X, Dir.Z, Dir.Y)](FRHICommandListImmediate&) { S->bLit = GMCTerrainLit = bLit; S->Light = L; }); }
void UMCTerrainGpuComponent::SetRole(int32 Role) { ENQUEUE_RENDER_COMMAND(MCTerrainRole)([S = Scene, Role](FRHICommandListImmediate&) { if (S->Parts[0] && Role > 1) { const auto& P = S->Parts[Role == 2 ? 0 : 1]; P->Role = Role; MCUltra_Register(P); } else { S->Role = Role; MCUltra_Register(S); } }); }
int64 UMCTerrainGpuComponent::PoolBytes() { return FMCTerrainPool::Bytes(); }
bool UMCTerrainGpuComponent::FacesFull() { static double Said = 0.0; const double Now = FPlatformTime::Seconds(); if (Now - Said > 60.0) { Said = Now; UE_LOG(LogMCTerrain, Log, TEXT("FACES: %s"), *MCFaces::Report()); } return MCFaces::TakeFull(); }
FMCGpuStats UMCTerrainGpuComponent::Stats() const { if (!Scene) return {}; FScopeLock Lock(&Scene->StatLock); FMCGpuStats S = Scene->Told; S.Drawn = Scene->DrawnNow; return S; }
FPrimitiveSceneProxy* UMCTerrainGpuComponent::CreateSceneProxy() { return Scene && Material ? new FMCTerrainProxy(this, Scene, Material, Kinds, bSorted) : nullptr; }
FBoxSphereBounds UMCTerrainGpuComponent::CalcBounds(const FTransform& T) const { return FBoxSphereBounds(FBox(FVector(-5e5), FVector(5e5))).TransformBy(T); } // 5 km each way: the card does the culling
