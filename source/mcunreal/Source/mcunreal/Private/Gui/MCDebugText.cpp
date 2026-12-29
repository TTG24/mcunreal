#include "Gui/MCDebugText.h"
#include "Gui/MCChat.h"
#include "Camera/PlayerCameraManager.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Entity/MCEntityActor.h"
#include "Entity/MCEntityStore.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCDebugCharts.h"
#include "Gui/MCDebugOptionsScreen.h"
#include "Gui/MCEnvAttributeScreen.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Gui/MCHudState.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCServerDebug.h"
#include "Misc/EngineVersion.h"
#include "Net/MCConnection.h"
#include "Net/MCServerPacks.h"
#include "Net/MCTagStore.h"
#include "Player/MCAim.h"
#include "Player/MCItemData.h"
#include "Player/MCOptions.h"
#include "Player/MCOwnBody.h"
#include "Player/MCPhysics.h"
#include "Render/MCPostEffects.h"
#include "Render/MCSectionGraph.h"
#include "Render/MCUpscale.h"
#include "RHIGlobals.h"
#include "Sound/MCSoundEngine.h"
#include "Sound/MCSoundLoops.h"
#include "Thread/MeshJobPool.h"
#include "UObject/UObjectGlobals.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCParticles.h"
#include "World/MCWorldManager.h"

void MCSoundEngine_CacheStats(int32& Count, int64& Bytes);
namespace
{
constexpr int32 LineH = 9, White = 0xFFFFFF, Yes = 0x00FF00, No = 0xFF0000;
struct FFact { FString Name; FMCRichText Value; };
struct FRow { enum EKind : uint8 { Words, LightMap, Sections, Loading }; EKind Kind = Words; FMCRichText Text; bool bInk = false; int32 Ink = 0; }; // Ink: a small square of this colour behind the words
enum class ESide : uint8 { Any, Left, Right };
struct FPanel { FString Title; int32 Mark = -1; ESide Side = ESide::Any; TArray<FFact> Facts; TArray<FRow> Rows; bool Empty() const { return !Facts.Num() && !Rows.Num(); } }; // Mark: the colour of the stripe at the edge
struct FSubject { const TCHAR* Title; int32 Mark; ESide Side; };
constexpr FSubject AboutPosition{ TEXT("Position"), 0xFFFFFF, ESide::Left }, AboutChunks{ TEXT("Chunk Rendering"), 0xF0B0A0, ESide::Any }, Heights{ TEXT("Heightmap"), 0x00AAFF, ESide::Any }, AboutLights{ TEXT("Light"), 0xFFFF00, ESide::Any }, SeenBlock{ TEXT("Looking At Block"), 0xCC00FF, ESide::Any }, SeenEntity{ TEXT("Looking At Entity"), 0x00FFCC, ESide::Any }, SeenFluid{ TEXT("Looking At Fluid"), 0xFFCC00, ESide::Any },
	AboutMemory{ TEXT("Memory"), 0xFF9B00, ESide::Right }, Costs{ TEXT("Performance Impactors"), 0x00FF00, ESide::Right }, Computer{ TEXT("System Specs"), 0xFF0000, ESide::Right }, Surrounds{ TEXT("Environment Attribute"), -1, ESide::Any }, Making{ TEXT("Chunk Generation"), 0x99FFAA, ESide::Any }, Spawning{ TEXT("Entity Spawn Counts"), 0xFF4444, ESide::Any }, AboutOther{ TEXT(""), -1, ESide::Any }, AboutHelp{ TEXT("Help"), -1, ESide::Any };

FMCRichText Ink(const FString& Text, int32 Rgb) { FMCTextRun R; R.Text = Text; R.bHasColor = true; R.Color = Rgb; return { R }; }
FMCRichText Mark(const FString& S) // what stands in braces is white, the words around it stay grey
{
	FMCRichText Out; int32 From = 0; for (int32 I = 0; I <= S.Len(); ++I) if (I == S.Len() || S[I] == '{' || S[I] == '}') { const FString Part = S.Mid(From, I - From); const bool bWhite = From > 0 && S[From - 1] == '{'; if (Part.Len()) Out.Append(bWhite ? Ink(Part, White) : MCPlainText(Part)); From = I + 1; } return Out;
}
FMCRichText Truth(bool b) { return Ink(b ? TEXT("true") : TEXT("false"), b ? Yes : No); }
FString Three(int64 N) { return FString::Printf(TEXT("%03lld"), N); }
APlayerController* Viewer() { return GEngine && GEngine->GameViewport ? GEngine->GetFirstLocalPlayerController(GEngine->GameViewport->GetWorld()) : nullptr; }
UMCWorldManager* WorldOf(const UMCConnection& C) { UWorld* W = C.GetWorld(); return W ? W->GetSubsystem<UMCWorldManager>() : nullptr; }
bool Inside(int32 Y) { const FMCEnvironment& E = FMCEnvironment::Get(); return Y >= E.MinY() && Y < E.MinY() + E.Height(); }

struct FReport // goes through the entries in the order of their names; a panel stands where its first entry stands
{
	const UMCConnection& C; int32 Fps = 0; TArray<FPanel> Panels; TArray<FMCRichText> First; const FMCServerDebug* Server = GMCServerDebug.Fresh() ? &GMCServerDebug : nullptr; const FVector Feet = GMCPlayer.Pos; const FIntVector Cell = FIntVector(FMath::FloorToInt32(Feet.X), FMath::FloorToInt32(Feet.Y), FMath::FloorToInt32(Feet.Z));
	const bool bOwnWorld = GMCServerPacks.ServerKey == MCOwnWorldKey(), bLess = GMCHud.bReducedDebug || GMCOptions.Get(TEXT("reducedDebugInfo")) != 0; FMCBlockHit Block; bool bBlock = false; FIntVector Fluid = FIntVector::ZeroValue; FMCPhysState FluidIs;
	FReport(const UMCConnection& InC, int32 InFps) : C(InC), Fps(InFps) {}

	bool Wants(const TCHAR* Entry) const { const int32 When = GMCDebugEntries.GetStatus(Entry); return When != FMCDebugLines::Never && (GMCF3Open || When != FMCDebugLines::WithF3) && MCDebugEntryAllowed(Entry, bLess); }
	FPanel& In(const FSubject& S) { if (FPanel* P = Panels.FindByPredicate([&S](const FPanel& X) { return X.Title == S.Title; })) return *P; FPanel& P = Panels.AddDefaulted_GetRef(); P.Title = S.Title; P.Mark = S.Mark; P.Side = S.Side; return P; }
	void Fact(const FSubject& S, const FString& Name, const FString& Value) { In(S).Facts.Add({ Name, Mark(Value) }); } void Fact(const FSubject& S, const FString& Name, FMCRichText Value) { In(S).Facts.Add({ Name, MoveTemp(Value) }); }
	void Row(const FSubject& S, const FString& Words) { FRow R; R.Text = Mark(Words); In(S).Rows.Add(MoveTemp(R)); } void Picture(const FSubject& S, FRow::EKind Kind) { FRow R; R.Kind = Kind; In(S).Rows.Add(MoveTemp(R)); }
	void Tags(const FSubject& S, const TCHAR* Registry, int32 Id) { TArray<FString> All; if (const TMap<FString, TArray<int32>>* Reg = GMCTags.Registries.Find(Registry)) for (const auto& T : *Reg) if (T.Value.Contains(Id)) All.Add(TEXT("#") + T.Key); All.Sort(); for (const FString& T : All) Row(S, T); }

	void Look() // block and fluid at the crosshair, up to 20 blocks away
	{
		constexpr double Far = 20; const FVector Eye = Feet + FVector(0, GMCPlayer.EyeHeight(), 0), Way = MCAim_Way(GMCPlayer.YRot, GMCPlayer.XRot); double End = Far; bBlock = MCRaycastBlocks(C, Eye, Way, (float)Far, Block); if (bBlock) End = FVector::Dist(Eye, FVector((double)Block.PosX + Block.CursorX, (double)Block.PosY + Block.CursorY, (double)Block.PosZ + Block.CursorZ));
		for (double T = 0; T < End && !FluidIs.Fluid; T += 0.05) { const FVector P = Eye + Way * T; Fluid = FIntVector(FMath::FloorToInt32(P.X), FMath::FloorToInt32(P.Y), FMath::FloorToInt32(P.Z)); FluidIs = FMCPhysicsData::Get().State(C.GetBlockStateAt(Fluid.X, Fluid.Y, Fluid.Z)); }
	}
	const FMCEntityRecord* Entity() const { return GMCHud.TargetEid >= 0 ? C.EntityStore.Find(GMCHud.TargetEid) : nullptr; }
	void Where(const FSubject& S, const FIntVector& P) { Fact(S, TEXT("Coordinates"), FString::Printf(TEXT("{%d}, {%d}, {%d}"), P.X, P.Y, P.Z)); }

	// ---- the entries ----
	void Coordinates()
	{
		const int32 X = Cell.X >> 4, Z = Cell.Z >> 4; Fact(AboutPosition, TEXT("XYZ"), FString::Printf(TEXT("{%.3f} / {%.5f} / {%.3f}"), Feet.X, Feet.Y, Feet.Z)); Fact(AboutPosition, TEXT("Block"), FString::Printf(TEXT("{%d} {%d} {%d}"), Cell.X, Cell.Y, Cell.Z)); Fact(AboutPosition, TEXT("Chunk"), FString::Printf(TEXT("{%d} {%d} {%d} [{%d} {%d} in {r.%d.%d.mca}]"), X, Cell.Y >> 4, Z, X & 31, Z & 31, X >> 5, Z >> 5));
		static const TCHAR* const Names[] = { TEXT("south"), TEXT("west"), TEXT("north"), TEXT("east") }; static const TCHAR* const Axes[] = { TEXT("positive Z"), TEXT("negative X"), TEXT("negative Z"), TEXT("positive X") }; const int32 D = FMath::FloorToInt32(GMCPlayer.YRot / 90 + 0.5) & 3;
		Fact(AboutPosition, TEXT("Facing"), FString::Printf(TEXT("{%s} ({Towards %s}) ({%.1f} / {%.1f})"), Names[D], Axes[D], FRotator::NormalizeAxis(GMCPlayer.YRot), GMCPlayer.XRot)); Fact(AboutPosition, TEXT("Dimension"), TEXT("{") + FMCEnvironment::Get().DimensionType() + TEXT("}"));
	}
	void RenderedChunks()
	{
		const UMCWorldManager* W = WorldOf(C); const APlayerController* P = Viewer(); if (!W) return; int32 Shown = 0, All = 0, Queued = 0, A = 0, B = 0, D = 0, E = 0, Free = 0; if (P && P->PlayerCameraManager) { const FVector Eye = P->PlayerCameraManager->GetCameraLocation() / 100; const FMCViewPlanes View = MCDebug_ViewPlanes(P, FVector(Eye.X, Eye.Z, Eye.Y)); MCSectionGraph::Update(C, *W, View); MCSectionGraph::Counts(View, Shown, All); }
		GMCMeshJobPoolStats(Queued, A, B, D, E); TSet<int64> Keys; GMCMeshJobPoolScheduled(Keys, Free); Fact(AboutChunks, TEXT("Chunk Sections"), FString::Printf(TEXT("{%d} / {%d}"), Shown, All)); Fact(AboutChunks, TEXT("View Distance"), FString::Printf(TEXT("{%d}"), FMCEnvironment::Get().RenderDistance)); Fact(AboutChunks, TEXT("Queued"), FString::Printf(TEXT("{%d}"), Queued)); Fact(AboutChunks, TEXT("Avail Buffers"), FString::Printf(TEXT("{%d}"), Free));
	}
	void LoadedThings()
	{
		const int32 Side = (FMath::Max(2, C.JoinGameChunkRadius) + 3) * 2 + 1; TSet<FIntVector> In16; for (const auto& E : C.EntityStore.Entities) { const FVector& P = E.Value.Pos; In16.Add(FIntVector(FMath::FloorToInt32(P.X / 16), FMath::FloorToInt32(P.Y / 16), FMath::FloorToInt32(P.Z / 16))); }
		Fact(Costs, TEXT("Client Chunks"), FString::Printf(TEXT("{%d} loaded ({%d} max)"), C.Chunks.Num(), Side * Side)); Fact(Costs, TEXT("Client Entities"), FString::Printf(TEXT("{%d} in {%d} sections ({%d} ticking chunks)"), C.EntityStore.Entities.Num(), In16.Num(), In16.Num())); if (Server) { Fact(Costs, TEXT("Server Chunks"), FString::Printf(TEXT("{%d loaded}"), Server->Chunks)); Fact(Costs, TEXT("Server Entities"), TEXT("{") + Server->Entities + TEXT("}")); }
	}
	void EnvironmentValue() // what the biome, the time and the weather make of one value, layer by layer
	{
		if (GMCEnvAttrSelected.IsEmpty()) return; const FString Id = GMCEnvAttrSelected.Contains(TEXT(":")) ? GMCEnvAttrSelected : TEXT("minecraft:") + GMCEnvAttrSelected; enum { Flag, Number, Words, Rgb, Argb }; const int32 Shape = MCEnvAttrShape(Id); const FMCEnvironment& Env = FMCEnvironment::Get(); FString Short = Id; Short.RemoveFromStart(TEXT("minecraft:visual/")); TArray<FMCEnvironment::FLayerValue> Layers; const FVector4f End = Env.ValueAt(Short, nullptr, &Layers);
		auto Say = [Shape](const FVector4f& V) { return Shape == Flag ? FString(V.X ? TEXT("true") : TEXT("false")) : Shape == Number ? FString::Printf(TEXT("%.4f"), V.X) : Shape == Rgb ? FString::Printf(TEXT("(%.4f, %.4f, %.4f)"), V.X, V.Y, V.Z) : Shape == Argb ? FString::Printf(TEXT("(%.4f, %.4f, %.4f, %.4f)"), V.X, V.Y, V.Z, V.W) : FString(TEXT("...")); };
		auto Put = [&](const FString& Name, FString Text, const FVector4f* Shown = nullptr) { const int32 Room = 98 - Name.Len(); const bool bLong = Text.Len() > Room; FRow R; R.Text = Mark(Name + TEXT(": {") + (bLong ? Text.Left(Room - 3) : Text) + TEXT("}") + (bLong ? TEXT("...") : TEXT(""))); if (Shown && Shape >= Rgb) { auto B = [](float F) { return (uint32)FMath::Clamp(FMath::FloorToInt32(F * 255), 0, 255); }; R.bInk = true; R.Ink = (int32)((Shape == Argb ? B(Shown->W) : 255u) << 24 | B(Shown->X) << 16 | B(Shown->Y) << 8 | B(Shown->Z)); } In(Surrounds).Rows.Add(MoveTemp(R)); };
		Fact(Surrounds, TEXT("Attribute"), FString::Printf(TEXT("{%s} ({minecraft:%s}, {%s})"), *Id, MCEnvAttrTypeName(Id), Id.EndsWith(TEXT("fast_lava")) ? TEXT("global") : TEXT("positional"))); static const TCHAR* const Does[] = { TEXT("override"), TEXT("multiply"), TEXT("maximum") }; int32 N = 0;
		for (const FMCEnvironment::FLayerValue& Y : Layers)
		{
			if (Y.Kind < 0) { Put(TEXT("Default"), Say(Y.After), &Y.After); continue; } Put(FString::Printf(TEXT("Layer %d"), N++), FString(MCEnvLayerKindName((uint8)Y.Kind)) + (Y.bOff ? TEXT(" [disabled]") : TEXT(""))); TArray<FString> How; if (Y.Kind == 1) How.Add(Env.BiomeName()); if (Y.Mod < UE_ARRAY_COUNT(Does)) How.Add(FString::Printf(TEXT("%s(%s)"), Does[Y.Mod], *Say(Y.Arg))); if (How.Num()) Put(TEXT(" Modifier"), FString::Join(How, TEXT(" "))); Put(TEXT(" After layer"), Say(Y.After), &Y.After);
		}
		Put(TEXT("Result"), Say(End), &End);
	}
	void HeightMaps()
	{
		const FMCChunk* Here = C.Chunks.Find((int64)(Cell.X >> 4) << 32 | (uint32)(Cell.Z >> 4)); if (!Here) return; static const TPair<const TCHAR*, bool> Maps[] = { { TEXT("(WG) Surface"), false }, { TEXT("Surface"), true }, { TEXT("(WG) Ocean Floor"), false }, { TEXT("Ocean Floor"), false }, { TEXT("Motion"), true }, { TEXT("Motion (w/o Leaves)"), true } }; // the second: the server sends it to players
		for (int32 I = 0; I < 6; ++I) { const int32 Mine = Here->GetHeightmap(I, Cell.X & 15, Cell.Z & 15) - 1; const bool bServer = Server && Server->bChunk; const int32 Theirs = bServer ? Server->Heights[I] : 0; Fact(Heights, Maps[I].Key, !Maps[I].Value ? bServer ? FString::Printf(TEXT("{%d}"), Theirs) : FString() : bServer && Theirs != Mine ? FString::Printf(TEXT("{%d} (client), {%d} (server)"), Mine, Theirs) : FString::Printf(TEXT("{%d}"), Mine)); }
	}
	void Difficulty() // grows with the days, the moon and the time that players spent here
	{
		if (!Server || !Server->bChunk || !Inside(Cell.Y)) return; const FMCEnvironment& Env = FMCEnvironment::Get(); const int32 Level = FMath::Clamp(GMCGameScreens.WorldDifficulty, 0, 3); const float Moon = FMath::Abs(4 - FMath::Clamp(Env.MoonPhase(), 0, 7)) / 4.0f, Days = FMath::Clamp((Env.DayTicks() - 72000) / 1440000.0f, 0.0f, 1.0f) / 4, Stay = FMath::Clamp(Server->Inhabited / 3600000.0f, 0.0f, 1.0f) * (Level == 3 ? 1 : 0.75f), Here = (Stay + FMath::Min(Moon / 4, Days)) * (Level == 1 ? 0.5f : 1), Total = Level * (0.75f + Days + Here);
		Fact(AboutOther, TEXT("Local Difficulty"), FString::Printf(TEXT("{%.2f} // {%.2f}"), Total, FMath::Clamp((Total - 2) / 2, 0.0f, 1.0f)));
	}
	void UsedMemory()
	{
		const FPlatformMemoryStats M = FPlatformMemory::GetStats(); constexpr int64 MiB = 1048576; const int64 Used = (int64)M.UsedPhysical, Peak = (int64)M.PeakUsedPhysical, All = FMath::Max<int64>(1, (int64)M.TotalPhysical); static int32 Cleanups = 0, WasCleanups = -1; static const FDelegateHandle Counter = FCoreUObjectDelegates::GetPostGarbageCollect().AddLambda([] { ++Cleanups; });
		static double Then = 0; static int64 Had = 0, Rate = 0; const double Now = FPlatformTime::Seconds(); if (Now - Then >= 0.5) { if (Then > 0 && WasCleanups == Cleanups) Rate = (int64)((Used - Had) / (Now - Then)); Then = Now; Had = Used; WasCleanups = Cleanups; } // measured twice a second, not over a clean-up
		Fact(AboutMemory, TEXT("Used"), FString::Printf(TEXT("{%2lld}%% {%s}/{%s}MiB"), Used * 100 / All, *Three(Used / MiB), *Three(All / MiB))); Fact(AboutMemory, TEXT("Alloc rate"), FString::Printf(TEXT("{%s}MiB/s"), *Three(Rate / MiB))); Fact(AboutMemory, TEXT("Allocated"), FString::Printf(TEXT("{%2lld}%% {%s}MiB"), Peak * 100 / All, *Three(Peak / MiB)));
	}
	void AllMemory()
	{
		const FPlatformMemoryStats M = FPlatformMemory::GetStats(); auto Put = [this](const TCHAR* Name, uint64 U, uint64 K, uint64 Max) { auto V = [](uint64 B) { return Three(B / 1048576); }; Fact(AboutMemory, Name, FString::Printf(TEXT("i={000}MiB u={%s}MiB c={%s}MiB m={%s}MiB"), *V(U), *V(K), *V(Max))); };
		Put(TEXT("Heap"), M.UsedPhysical, M.PeakUsedPhysical, M.TotalPhysical); Put(TEXT("Non-heap"), M.UsedVirtual > M.UsedPhysical ? M.UsedVirtual - M.UsedPhysical : 0, M.UsedVirtual, M.TotalVirtual);
	}
	void Settings()
	{
		auto Put = [this](const TCHAR* Name, const FString& V) { Fact(Costs, Name, TEXT("{") + V + TEXT("}")); }; auto Opt = [](const TCHAR* Name) { return (int32)GMCOptions.Get(Name); }; auto OnOff = [](bool b) { return FString(b ? TEXT("On") : TEXT("Off")); }; const int32 Clouds = Opt(TEXT("renderClouds")), Filter = Opt(TEXT("textureFiltering"));
		Put(TEXT("OIT"), OnOff(Opt(TEXT("improvedTransparency")) != 0)); Put(TEXT("Clouds"), Clouds == 0 ? TEXT("Off") : Clouds == 1 ? TEXT("Fast") : TEXT("Fancy")); Put(TEXT("Biome Blend"), FString::FromInt(Opt(TEXT("biomeBlendRadius")))); if (Filter == 2) Fact(Costs, TEXT("Filtering"), FString::Printf(TEXT("{Anisotropic} {%d}x"), 1 << Opt(TEXT("maxAnisotropyBit")))); else Put(TEXT("Filtering"), Filter == 1 ? TEXT("FXAA") : TEXT("None")); Put(TEXT("Multi-draw"), OnOff(true));
	}
	void Hardware()
	{
		const FIntPoint Size = GSystemResolution.ResX > 0 ? FIntPoint(GSystemResolution.ResX, GSystemResolution.ResY) : FIntPoint::ZeroValue; Fact(Computer, TEXT("Engine"), TEXT("{") + FEngineVersion::Current().ToString(EVersionComponent::Patch) + TEXT("}")); Fact(Computer, TEXT("CPU"), TEXT("{") + FPlatformMisc::GetCPUBrand().TrimStartAndEnd() + TEXT("}")); Fact(Computer, TEXT("Display"), FString::Printf(TEXT("{%d}x{%d}"), Size.X, Size.Y));
		Row(Computer, GRHIAdapterName); if (GDynamicRHI) Row(Computer, GDynamicRHI->GetName()); if (const FString Card = MCGraphicsMemoryLine(); Card.Len()) Row(Computer, Card);
	}
	void Speed()
	{
		FString Of; if (Server) Of = FString::Printf(TEXT("{Integrated} @ {%.1f}/{%s} ms"), Server->TickMs, Server->bSprinting ? TEXT("-") : *FString::Printf(TEXT("%.1f"), 1000 / FMath::Max(1.0f, GMC264TickRateManager.TickRate))); else Of = TEXT("\"{") + C.ServerBrand + TEXT("}\""); const bool bStill = !GMC264TickRateManager.RunsNormally(); if (Server && Server->bSprinting) Of += TEXT(" ({sprinting})"); else if (bStill) Of += TEXT(" ({frozen})");
		Fact(AboutOther, TEXT("Server"), Of); Fact(AboutOther, TEXT("Packets"), FString::Printf(TEXT("{%.0f} tx, {%.0f} rx"), C.GetAverageSentPackets(), C.GetAverageReceivedPackets()));
	}
	void SeenBlockState() { if (!bBlock) return; const FIntVector P(Block.PosX, Block.PosY, Block.PosZ); Where(SeenBlock, P); const FMCBlockState* B = GMCBlockRegistry.GetState(C.GetBlockStateAt(P.X, P.Y, P.Z)); if (!B) return; Fact(SeenBlock, TEXT("Type"), TEXT("{minecraft:") + B->Name + TEXT("}")); TMap<FString, FString> Props = B->Props; Props.KeySort(TLess<FString>()); for (const auto& Q : Props) if (Q.Value == TEXT("true") || Q.Value == TEXT("false")) Fact(SeenBlock, Q.Key, Truth(Q.Value == TEXT("true"))); else Fact(SeenBlock, Q.Key, TEXT("{") + Q.Value + TEXT("}")); }
	void SeenFluidState() { if (!FluidIs.Fluid) return; Where(SeenFluid, Fluid); Fact(SeenFluid, TEXT("Type"), FluidIs.Fluid == 1 ? TEXT("{minecraft:water}") : TEXT("{minecraft:lava}")); Fact(SeenFluid, TEXT("source"), Truth(FluidIs.Amount == 8 && !FluidIs.Falling)); Fact(SeenFluid, TEXT("level"), FString::Printf(TEXT("{%d}"), FluidIs.Amount)); }
	void Keys()
	{
		auto Key = [](const TCHAR* K) { return FString::Printf(TEXT("[F3+%s]"), K); }; auto Chart = [&Key](const TCHAR* K, const TCHAR* Name, bool bOn) { return Key(K) + TEXT(" ") + Name + (bOn ? TEXT(" visible") : TEXT(" hidden")); }; Row(AboutHelp, TEXT("Debug charts: ") + Chart(TEXT("1"), TEXT("Profiler"), GMCChartProfilerOn) + TEXT("; ") + Chart(TEXT("2"), bOwnWorld ? TEXT("fps + tps") : TEXT("fps"), GMCChartFpsOn) + TEXT(";"));
		Row(AboutHelp, Chart(TEXT("3"), bOwnWorld ? TEXT("Ping") : TEXT("Bandwidth + Ping"), GMCChartNetworkOn) + TEXT("; ") + Chart(TEXT("4"), TEXT("Lightmap"), Wants(TEXT("lightmap_texture")))); if (!bLess) Row(AboutHelp, Key(TEXT("5")) + TEXT(" Environment attributes")); Row(AboutHelp, TEXT("To edit: press ") + Key(TEXT("F6")));
	}

	void Fill()
	{
		if (Wants(TEXT("fps"))) { const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")); const int32 Limit = V && V->GetInt() > 0 ? V->GetInt() / MCUpscale_FrameFactor() : 0; First.Add(MCPlainText(FString::Printf(TEXT("%d fps T: %s @%dHz"), Fps, Limit ? *LexToString(Limit) : TEXT("inf"), FPlatformMisc::GetMaxRefreshRate()))); }
		if (Wants(TEXT("game_version"))) First.Add(MCPlainText(FString::Printf(TEXT("Minecraft %s (%s/vanilla)"), MC_VERSION_NAME, MC_VERSION_NAME))); Look(); const FMCEnvironment& Env = FMCEnvironment::Get(); const UMCWorldManager* W = WorldOf(C); const FMCEntityRecord* E = Entity(); auto Num = [](int32 N) { return FString::Printf(TEXT("{%d}"), N); };
		const TPair<const TCHAR*, TFunction<void()>> Entries[] = {
			{ TEXT("biome"), [&] { if (Inside(Cell.Y)) Fact(AboutPosition, TEXT("Biome"), TEXT("{") + Env.BiomeName() + TEXT("}")); } },
			{ TEXT("chunk_generation_stats"), [&] { if (Server) for (const auto& P : Server->Generation) Fact(Making, P.Key, TEXT("{") + P.Value + TEXT("}")); } },
			{ TEXT("chunk_load_status"), [&] { if (Server && Server->Status.Num()) Picture(Making, FRow::Loading); } },
			{ TEXT("chunk_render_stats"), [&] { RenderedChunks(); } },
			{ TEXT("chunk_section_status"), [&] { Picture(AboutChunks, FRow::Sections); } },
			{ TEXT("chunk_source_stats"), [&] { LoadedThings(); } },
			{ TEXT("day_count"), [&] { Fact(AboutOther, TEXT("Day"), Num((int32)(Env.DayTicks() / 24000))); } },
			{ TEXT("detailed_memory"), [&] { AllMemory(); } },
			{ TEXT("entity_render_stats"), [&] { Fact(AboutOther, TEXT("Entities"), FString::Printf(TEXT("{%d} / {%d}"), MCEntity_ShownCount() + MCOwnBody_Shown(), C.EntityStore.Entities.Num() + 1)); Fact(AboutOther, TEXT("Simulation Distance"), Num(C.JoinGameSimulationDistance)); } },
			{ TEXT("entity_spawn_counts"), [&] { if (!Server || !Server->bSpawns) return; Fact(Spawning, TEXT("Chunks"), Num(Server->SpawnChunks)); for (const auto& P : Server->Spawns) Fact(Spawning, P.Key, Num(P.Value)); } },
			{ TEXT("environment_attribute"), [&] { EnvironmentValue(); } },
			{ TEXT("gpu_utilization"), [&] { const float Use = GRHISupportsGPUUsage && RHIGetGPUUsage ? 100 * RHIGetGPUUsage(0).CurrentProcessMHz : 0; if (Use > 100) Fact(AboutOther, TEXT("GPU Utilization"), Ink(TEXT("100%"), No)); else Fact(AboutOther, TEXT("GPU Utilization"), FString::Printf(TEXT("{%d}%%"), FMath::RoundToInt32(Use))); } },
			{ TEXT("heightmap"), [&] { HeightMaps(); } },
			{ TEXT("light_levels"), [&] { if (!W) return; const int32 B = W->GetBlockLight(Cell.X, Cell.Y, Cell.Z), S = Env.HasSkyLight() ? (int32)W->GetSkyLight(Cell.X, Cell.Y, Cell.Z) : 0; Fact(AboutOther, TEXT("Light"), FString::Printf(TEXT("{%d} ({%d} sky, {%d} block)"), FMath::Max(B, S), S, B)); } },
			{ TEXT("lightmap_texture"), [&] { Picture(AboutLights, FRow::LightMap); } },
			{ TEXT("local_difficulty"), [&] { Difficulty(); } },
			{ TEXT("looking_at_block_state"), [&] { SeenBlockState(); } },
			{ TEXT("looking_at_block_tags"), [&] { if (bBlock) Tags(SeenBlock, TEXT("minecraft:block"), FMCGameplayData::Get().BlockOf(C.GetBlockStateAt(Block.PosX, Block.PosY, Block.PosZ))); } },
			{ TEXT("looking_at_entity"), [&] { if (!E) return; Fact(SeenEntity, TEXT("Coordinates"), FString::Printf(TEXT("{%.2f}, {%.2f}, {%.2f}"), E->Pos.X, E->Pos.Y, E->Pos.Z)); Fact(SeenEntity, TEXT("Type"), TEXT("{") + E->TypeName + TEXT("}")); } },
			{ TEXT("looking_at_entity_tags"), [&] { if (E) Tags(SeenEntity, TEXT("minecraft:entity_type"), E->TypeNetId); } },
			{ TEXT("looking_at_fluid_state"), [&] { SeenFluidState(); } },
			{ TEXT("looking_at_fluid_tags"), [&] { if (FluidIs.Fluid) Tags(SeenFluid, TEXT("minecraft:fluid"), FluidIs.Fluid); } },
			{ TEXT("memory"), [&] { UsedMemory(); } },
			{ TEXT("particle_render_stats"), [&] { Fact(Costs, TEXT("Particles"), FString::Printf(TEXT("{SQ %d IP %d EG %d NR %d T %d}"), MCParticles::Count(EMCMoteGroup::Quads), MCParticles::Count(EMCMoteGroup::Items), MCParticles::Count(EMCMoteGroup::Guardians), MCParticles::Count(EMCMoteGroup::Hidden), MCParticles::Count())); } },
			{ TEXT("player_position"), [&] { Coordinates(); } },
			{ TEXT("player_section_position"), [&] { Fact(AboutPosition, TEXT("Section-Relative"), FString::Printf(TEXT("{%02d %02d %02d}"), Cell.X & 15, Cell.Y & 15, Cell.Z & 15)); } },
			{ TEXT("player_speed"), [&] { Fact(AboutPosition, TEXT("Speed"), FString::Printf(TEXT("{%.3f} blocks/tick"), (GMCPlayer.Pos - GMCPlayer.PrevPos).Size())); } },
			{ TEXT("post_effects"), [&] { if (const TArray<FString>& On = MCPostEffects::GetActive(); On.Num()) Fact(AboutOther, TEXT("Post Effects"), TEXT("{") + FString::Join(On, TEXT(", ")) + TEXT("}")); } },
			{ TEXT("simple_performance_impactors"), [&] { Settings(); } },
			{ TEXT("sound_cache"), [&] { int32 N = 0; int64 Bytes = 0; MCSoundEngine_CacheStats(N, Bytes); Fact(AboutOther, TEXT("Sound Cache"), FString::Printf(TEXT("{%d} buffers, {%lld} MiB"), N, (Bytes + 1048575) / 1048576)); } },
			{ TEXT("sound_mood"), [&] { TArray<FString> N; FMCSoundEngine::Get().Status().Replace(TEXT("/"), TEXT(" ")).ParseIntoArrayWS(N); if (N.Num() == 6) Fact(AboutOther, TEXT("Sounds"), FString::Printf(TEXT("{%s}/{%s} static + {%s}/{%s} streaming"), *N[1], *N[2], *N[4], *N[5])); Fact(AboutOther, TEXT("Mood"), FString::Printf(TEXT("{%.2f}%%"), MCSoundLoops::Mood() * 100)); } },
			{ TEXT("system_specs"), [&] { Hardware(); } },
			{ TEXT("tps"), [&] { Speed(); } },
		};
		for (const auto& One : Entries) if (Wants(One.Key)) One.Value(); if (GMCF3Open) Keys(); auto Last = [](const FPanel& P) { return P.Title == AboutHelp.Title ? 2 : P.Title.IsEmpty() ? 1 : 0; }; Panels.RemoveAll([](const FPanel& P) { return P.Empty(); }); Panels.StableSort([&Last](const FPanel& A, const FPanel& B) { return Last(A) < Last(B); });
	}
};

// ---- layout and drawing ----
int32 Square(FRow::EKind Kind) { return Kind == FRow::LightMap ? 64 : Kind == FRow::Sections ? (FMCEnvironment::Get().RenderDistance * 2 + 1) * 5 - 2 : (GMCServerDebug.Radius * 2 + 1) * 5 - 1; }
int32 High(const FPanel& P) { int32 H = (P.Facts.Num() + (P.Title.Len() > 0)) * LineH; for (const FRow& R : P.Rows) H += R.Kind == FRow::Words ? LineH : Square(R.Kind); return H; }
void DrawPicture(FMCGuiList& L, const UMCConnection& C, FRow::EKind Kind, int32 X, int32 Y)
{
	auto Dot = [&L](int32 DX, int32 DY, int32 Size, uint32 Color) { L.Fill(DX, DY, DX + Size, DY + Size, (int32)Color); };
	if (Kind == FRow::LightMap) { const FMCEnvironment& Env = FMCEnvironment::Get(); const float Night = Env.NightVisionScale(); auto B = [](float F) { return (uint32)FMath::Clamp((int32)(F * 255), 0, 255); }; for (int32 Sky = 0; Sky < 16; ++Sky) for (int32 I = 0; I < 16; ++I) { const FVector3f V = Env.Lightmap(I, Sky, Night); Dot(X + I * 4, Y + (15 - Sky) * 4, 4, 0xFF000000u | B(V.X) << 16 | B(V.Y) << 8 | B(V.Z)); } return; }
	if (Kind == FRow::Loading) { const int32 N = GMCServerDebug.Radius * 2 + 1, Mid = (N * 5 - 1) / 2; Dot(X + Mid - 3, Y + Mid - 3, 6, 0xFFFF0000u); for (int32 I = 0; I < GMCServerDebug.Status.Num() && I < N * N; ++I) Dot(X + I / N * 5, Y + I % N * 5, 3, FMCServerDebug::StatusColor(GMCServerDebug.Status[I])); return; }
	UMCWorldManager* W = WorldOf(C); const APlayerController* P = Viewer(); TSet<FIntPoint> Seen; if (W && P && P->PlayerCameraManager) { const FVector Eye = P->PlayerCameraManager->GetCameraLocation() / 100; const FMCViewPlanes View = MCDebug_ViewPlanes(P, FVector(Eye.X, Eye.Z, Eye.Y)); MCSectionGraph::Update(C, *W, View); MCSectionGraph::Columns(View, Seen); } // every chunk around: how far its picture is, a white frame when it is seen
	TSet<int64> Waits; int32 Free = 0; GMCMeshJobPoolScheduled(Waits, Free); const int32 R = FMCEnvironment::Get().RenderDistance, CX = FMath::FloorToInt32(GMCPlayer.Pos.X / 16), CZ = FMath::FloorToInt32(GMCPlayer.Pos.Z / 16); for (int32 Z = -R; Z <= R; ++Z) for (int32 I = -R; I <= R; ++I) { const int32 DX = X + (R + I) * 5, DY = Y + (R + Z) * 5; if (Seen.Contains(FIntPoint(CX + I, CZ + Z))) Dot(DX - 1, DY - 1, 5, 0xFFFFFFFFu); Dot(DX, DY, 3, W ? W->SectionStatusColor(UMCWorldManager::ChunkKey(CX + I, CZ + Z), Waits) : 0xFFFF0000u); }
}
void DrawPanel(FMCGuiList& L, const UMCConnection& C, const FPanel& P, int32 Y, int32 ScreenW, bool bLeft)
{
	constexpr int32 Dark = (int32)0x90303030, Darker = (int32)0x90505050, Light = (int32)0xFFE0E0E0, Grey = (int32)0xFFD0D0D0; const FMCRichText Title = MCPlainText(P.Title); int32 Names = 0, W = P.Title.Len() ? L.WidthOf(Title) + 3 : 0; for (const FFact& F : P.Facts) Names = FMath::Max(Names, L.WidthOf(MCPlainText(F.Name))); for (const FFact& F : P.Facts) W = FMath::Max(W, Names + 5 + L.WidthOf(F.Value)); for (const FRow& R : P.Rows) W = FMath::Max(W, R.Kind == FRow::Words ? L.WidthOf(R.Text) + (R.bInk ? 11 : 0) : Square(R.Kind));
	const int32 X = bLeft ? 3 : ScreenW - 3 - W, Top = Y, H = High(P); if (P.Title.Len()) { L.Fill(X - 1, Y - 1, X + W + 1, Y + LineH - 1, Dark); L.String(Title, X + 3, Y, -1, false); Y += LineH; } L.Fill(X - 1, Y - 1, X + W + 1, Top + H + 1, Darker);
	for (const FFact& F : P.Facts) { L.String(MCPlainText(F.Name + TEXT(":")), X + Names - L.WidthOf(MCPlainText(F.Name)), Y, Light, false); L.String(F.Value, X + Names + 5, Y, Grey, false); Y += LineH; } if (P.Facts.Num() && P.Rows.Num()) Y += 2;
	for (const FRow& R : P.Rows) { if (R.Kind != FRow::Words) { DrawPicture(L, C, R.Kind, X, Y); Y += Square(R.Kind); continue; } L.String(R.Text, X, Y, Light, false); if (R.bInk) { const int32 At = X + L.WidthOf(R.Text) + 3; L.Fill(At, Y, At + 8, Y + 8, (int32)0xFF000000); L.Fill(At + 1, Y + 1, At + 7, Y + 7, R.Ink); } Y += LineH; } if (P.Mark >= 0) L.Fill(bLeft ? 0 : ScreenW - 1, Top - 1, bLeft ? 1 : ScreenW, Top + H + 1, (int32)0xFF000000 | P.Mark);
}
void Sort(FReport& R, TArray<const FPanel*> (&Side)[2], FPanel (&Head)[2]) // some panels have their side, the others go where there is more room
{
	for (int32 I = 0; I < R.First.Num(); ++I) { FRow Row; Row.Text = R.First[I]; Head[I % 2].Rows.Add(MoveTemp(Row)); } int32 Used[2] = {}; auto Put = [&](const FPanel& P, int32 To) { Side[To].Add(&P); Used[To] += High(P) + LineH; }; for (const FPanel& P : R.Panels) if (P.Side != ESide::Any) Put(P, P.Side == ESide::Right); for (const FPanel& P : R.Panels) if (P.Side == ESide::Any) Put(P, Used[0] >= Used[1]);
}
}
void MCDebug_Draw(FMCGuiList& L, const FMCGuiScale& S, const UMCConnection& C, int32 Fps)
{
	const int32 Wanted = (int32)GMCOptions.Get(TEXT("debugGuiScale")), Largest = FMath::Max(1, FMath::Min(S.FbW / 320, S.FbH / 240)), Scale = Wanted > 0 ? FMath::Min(Wanted, Largest) : Wanted == 0 ? FMath::Max(1, Largest / 2) : S.S; const bool bSmaller = Scale < S.S; const int32 W = bSmaller ? S.FbW / Scale : S.GuiW, H = bSmaller ? S.FbH / Scale : S.GuiH; if (bSmaller) L.Pivot(0, 0, (double)Scale / S.S, (double)Scale / S.S); // it may be smaller than the rest
	FReport R(C, Fps); R.Fill(); TArray<const FPanel*> Side[2]; FPanel Head[2]; Sort(R, Side, Head); for (int32 I = 0; I < 2; ++I) { int32 Y = 2; auto Put = [&](const FPanel& P) { if (P.Empty()) return; DrawPanel(L, C, P, Y, W, I == 0); Y += High(P) + LineH; }; Put(Head[I]); for (const FPanel* P : Side[I]) Put(*P); } MCDChart_Draw(L, W, H); if (bSmaller) L.Restore();
}
void MCDebug_Plain(const UMCConnection& C, TArray<FString>& Out)
{
	FReport R(C, 0); R.Fill(); for (const FMCRichText& T : R.First) Out.Add(MCTextString(T)); for (const FPanel& P : R.Panels) { Out.Add(TEXT("[") + P.Title + TEXT("]")); for (const FFact& F : P.Facts) Out.Add(F.Name + TEXT(": ") + MCTextString(F.Value)); for (const FRow& Row : P.Rows) Out.Add(Row.Kind == FRow::Words ? MCTextString(Row.Text) : FString(TEXT("#"))); }
}
