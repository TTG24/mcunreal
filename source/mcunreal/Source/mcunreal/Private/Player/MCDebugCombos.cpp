// F3 held together with another key.
#include "Containers/Ticker.h"
#include "Entity/MCEntityHitboxes.h"
#include "Gui/MCChat.h"
#include "Gui/MCDebugCharts.h"
#include "Gui/MCDebugOptionsScreen.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCScreen.h"
#include "Gui/MCTooltip.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "Net/MCProtocol.h"
#include "Net/MCServerPacks.h"
#include "Player/MCDebugKeys.h"
#include "Player/MCKeyNames.h"
#include "World/MCMapStore.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Player/MCUnrealPlayerController.h"
#include "Render/MCAtlasLayout.h"
#include "Render/MCTextureUtil.h"
#include "UnrealClient.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"

namespace
{
void Line(const TCHAR* Key, std::initializer_list<FString> With) { GMCHud.Chat.Add(MCPlainText(MCLang(Key, With)), FMCChat::System); }
void File(const TCHAR* Key, const FString& Path) { FMCRichText P = MCPlainText(Path); for (FMCTextRun& R : P) R.bUnderlined = true; GMCHud.Chat.Add(MCNarrate_Rich(Key, { P }), FMCChat::System); }
void Flipped(const FString& Key, bool bOn) { MCDDebugFeedbackTranslated(*(Key + (bOn ? TEXT(".on") : TEXT(".off")))); }
void FlipOption(const TCHAR* Option, const TCHAR* Key) { const bool bOn = GMCOptions.Get(Option) <= 0; GMCOptions.Set(Option, bOn); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); Flipped(Key, bOn); }
bool SecretsHidden() { return GMCHud.bReducedDebug || GMCOptions.Get(TEXT("reducedDebugInfo")) != 0; } bool F3IsText() { return MCDModifierKey() == MCBoundKey(TEXT("key.debug.overlay")); } // F3 alone also opens the text
FString NameOf(const TCHAR* Action) { const FMCKeyMapping* K = GMCOptions.FindKey(Action); return K ? MCKey_Say(K->Key) : FString(); }

struct FTimes { bool bOn = false; double From = 0, Last = 0; TArray<int64> All; } Times; // how long every picture took, for ten seconds
void TimesEnd() { Times.bOn = false; const FString Dir = FPaths::ProjectSavedDir() / TEXT("debug/profiling"), Path = Dir / FString::Printf(TEXT("%s-world-%s.txt"), *FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H.%M.%S")), MC_VERSION_NAME); IFileManager::Get().MakeDirectory(*Dir, true); FFileHelper::SaveStringToFile(FString::JoinBy(Times.All, TEXT("\n"), [](int64 V) { return LexToString(V); }) + TEXT("\n"), *Path); File(TEXT("debug.profiling.stop"), Path); }
void TimesFlip()
{
	if (Times.bOn) { TimesEnd(); return; } Times.bOn = true; Times.From = Times.Last = FPlatformTime::Seconds(); Times.All.Reset(); FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { if (!Times.bOn) return false; const double Now = FPlatformTime::Seconds(); Times.All.Add((int64)((Now - Times.Last) * 1e9)); Times.Last = Now; if (Now - Times.From >= 10) TimesEnd(); return Times.bOn; })); Line(TEXT("debug.profiling.start"), { TEXT("10"), NameOf(TEXT("key.debug.modifier")), NameOf(TEXT("key.debug.profiling")) });
}
void SaveTextures() // the pictures that are made while the game runs
{
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Screenshots/debug"); IFileManager::Get().MakeDirectory(*Dir, true); auto Save = [&Dir](const FString& Name, const void* Px, int32 W, int32 H) { TArray<uint8> Png; if (MCEncodeBGRAtoPNG((const uint8*)Px, W, H, Png)) FFileHelper::SaveArrayToFile(Png, *(Dir / Name + TEXT(".png"))); }; if (const TArray<uint8>& Px = MCAtlasPixels(); Px.Num() >= (int32)(MCAtlas().W * MCAtlas().H * 4)) Save(TEXT("mcatlas"), Px.GetData(), MCAtlas().W, MCAtlas().H);
	IFileManager::Get().Copy(*(Dir / TEXT("mcitemsprites.png")), *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mcitems.png"))); const FMCEnvironment& Env = FMCEnvironment::Get(); TArray<FColor> Light; for (int32 Sky = 0; Sky < 16; ++Sky) for (int32 Block = 0; Block < 16; ++Block) { const FVector3f C = Env.Lightmap(Block, Sky, Env.NightVisionScale()); auto Byte = [](float V) { return (uint8)FMath::Clamp((int32)(V * 255), 0, 255); }; Light.Add(FColor(Byte(C.X), Byte(C.Y), Byte(C.Z))); } Save(TEXT("lightmap"), Light.GetData(), 16, 16);
	for (int32 I = 0; I < 65536; ++I) if (const FMCMap* M = MCMap_Find(I)) { TArray<FColor> Px; MCMap_Pixels(*M, Px); Save(FString::Printf(TEXT("map-%d"), I), Px.GetData(), 128, 128); } File(TEXT("debug.dump_dynamic_textures"), TEXT("Screenshots/debug"));
}
void SayVersion()
{
	MCDDebugFeedbackTranslated(TEXT("debug.version.header")); Line(TEXT("commands.version.id"), { MC_VERSION_NAME }); Line(TEXT("commands.version.name"), { MC_VERSION_NAME }); Line(TEXT("commands.version.data"), { LexToString(MC264::DataVersion) }); Line(TEXT("commands.version.series"), { TEXT("main") }); Line(TEXT("commands.version.protocol"), { LexToString(MC264::ProtocolVersion), FString::Printf(TEXT("0x%x"), MC264::ProtocolVersion) });
	Line(TEXT("commands.version.build_time"), { FString(TEXT(__DATE__)) + TEXT(" ") + TEXT(__TIME__) }); Line(TEXT("commands.version.pack.resource"), { TEXT("104.0") }); Line(TEXT("commands.version.pack.data"), { TEXT("129.0") }); Line(TEXT("commands.version.stable.yes"), {});
}
}
FKey MCDModifierKey() { return MCBoundKey(TEXT("key.debug.modifier")); }
void MCToggleFullscreen() { GMCOptions.Set(TEXT("fullscreen"), GMCOptions.Get(TEXT("fullscreen")) == 0); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCApplyMcOptions(); }
void MCScreenshotGrab(bool)
{
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Screenshots"), Time = FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H.%M.%S")); FString Name = Time + TEXT(".png"); IFileManager::Get().MakeDirectory(*Dir, true); for (int32 N = 2; FPaths::FileExists(Dir / Name); ++N) Name = FString::Printf(TEXT("%s_%d.png"), *Time, N); FScreenshotRequest::RequestScreenshot(Dir / Name, true, false); File(TEXT("screenshot.success"), Name);
}

void AMCUnrealPlayerController::MCDebugCrashKeyEdge() // both keys go down: it begins; one of them comes up: it was not meant
{
	const bool bHeld = McKeyDown(MCDModifierKey(), TEXT("f3")) && McKeyDown(MCBoundKey(TEXT("key.debug.crash")), TEXT("c")); if (bHeld == GMCCrashKeys.On()) return; if (!bHeld) { GMCCrashKeys.End(); return; } GMCCrashKeys.Begin(); GMCDebugUsedAsModifier = F3IsText();
}
void AMCUnrealPlayerController::MCF3PressKey() { MCDebugCrashKeyEdge(); }
void AMCUnrealPlayerController::MCF3ReleaseKey()
{
	MCDebugCrashKeyEdge(); if (GMCGameModeSwitcher.bOpen && Connection) { GMCGameModeSwitcher.Take(Connection, Connection->JoinGameGameType); GMCDebugUsedAsModifier = false; return; } if (F3IsText() && !GMCDebugUsedAsModifier) MCF3ToggleKey(); GMCDebugUsedAsModifier = false;
}
void AMCUnrealPlayerController::MCF3ToggleKey() { GMCF3Open = !GMCF3Open; }
void AMCUnrealPlayerController::MCHitboxesKey() { if (!Connection || !Connection->IsInPlay() || !McKeyDown(MCDModifierKey(), TEXT("f3")) || SecretsHidden()) return; GMCRenderHitboxes = !GMCRenderHitboxes; GMCDebugUsedAsModifier = true; Flipped(TEXT("debug.show_hitboxes"), GMCRenderHitboxes); }

void AMCUnrealPlayerController::MCDebugComboKey(FKey Key)
{
	enum { Chunks, Chat, Borders, Tooltips, Recreate, Version, Spectate, Modes, FocusPause, Textures, Packs, Profile, Where, Pie, Fps, Network, Light, Glass, Entries, Air, Count }; static const TCHAR* const Names[Count] = { TEXT("reloadChunk"), TEXT("clearChat"), TEXT("showChunkBorders"), TEXT("showAdvancedTooltips"), TEXT("copyRecreateCommand"), TEXT("dumpVersion"), TEXT("spectate"), TEXT("switchGameMode"), TEXT("focusPause"), TEXT("dumpDynamicTextures"), TEXT("reloadResourcePacks"), TEXT("profiling"), TEXT("copyLocation"), TEXT("profilingChart"), TEXT("fpsCharts"), TEXT("networkCharts"), TEXT("lightmapTexture"), TEXT("improvedTransparency"), TEXT("debugOptions"), TEXT("environmentAttributeOptions") };
	using EKind = FMCGameScreens::EKind; FMCGameScreens& G = GMCGameScreens; MCDebugCrashKeyEdge(); if (!McKeyDown(MCDModifierKey(), TEXT("f3")) || GMCChatOpen || GMCHud.Book.bOpen || GMCHud.Sign.bOpen || G.Kind == EKind::InBed) return; if (GMCCrashKeys.On() && FPlatformTime::Seconds() - GMCCrashKeys.Since > 0.1) { GMCDebugUsedAsModifier |= F3IsText(); return; }
	const bool bPlays = Connection && Connection->IsInPlay(), bOpen = !SecretsHidden(), bFree = G.Kind == EKind::None && GMCScr.Kind == MC_SCR_CLOSED && !GMCHud.bAdvOpen; bool bDid = false; auto Mode = [this](int32 To) { FMCWriter W; W.WriteVarInt(To); Connection->SendPlayPacket(0x05, W.Data); };
	for (int32 I = 0; I < Count; ++I)
	{
		if (!MCKey_Is(Key, *(FString(TEXT("key.debug.")) + Names[I]))) continue; bool bNow = true; switch (I)
		{
		case Chunks: if (UMCWorldManager* WM = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr; WM && Connection) for (const int64 K : WM->ChunkKeys()) { const int32 X = (int32)(K >> 32) * 16 + 8, Z = (int32)(uint32)K * 16 + 8, Y = FMath::FloorToInt32(McY); WM->SetBlockState(X, Y, Z, Connection->GetBlockStateAt(X, Y, Z)); } MCDDebugFeedbackTranslated(TEXT("debug.reload_chunks.message")); break;
		case Chat: GMCHud.Chat.Reset(); break; case Borders: bNow = bPlays && bOpen; if (bNow) { GMCChunkBordersOn = !GMCChunkBordersOn; Flipped(TEXT("debug.chunk_boundaries"), GMCChunkBordersOn); } break; case Tooltips: FlipOption(TEXT("advancedItemTooltips"), TEXT("debug.advanced_tooltips")); break;
		case Recreate: if (bPlays && bOpen) MCCopyRecreateCommand(*Connection, Connection->IsGameMaster(), !IsInputKeyDown(EKeys::LeftShift) && !IsInputKeyDown(EKeys::RightShift), this); break; case Version: SayVersion(); break; case Spectate: if (!bPlays || !Connection->IsGameMaster()) MCDDebugFeedbackTranslated(TEXT("debug.creative_spectator.error")); else Mode(!GMCPlayer.bSpectator ? 3 : McPrevGameMode >= 0 ? McPrevGameMode : 1); break;
		case Modes: if (GMCGameModeSwitcher.bOpen) { GMCGameModeSwitcher.Next(); bNow = false; } else if ((bNow = bPlays && bFree)) { if (Connection->IsGameMaster()) { GMCGameModeSwitcher.Open(Connection->JoinGameGameType, McPrevGameMode); MCTryCreateGameModeSwitcherWidget(TWeakObjectPtr<AMCUnrealPlayerController>(this), 0); } else MCDDebugFeedbackTranslated(TEXT("debug.gamemodes.error")); } break;
		case FocusPause: FlipOption(TEXT("pauseOnLostFocus"), TEXT("debug.pause_focus")); break; case Textures: SaveTextures(); break; case Packs: MCDDebugFeedbackTranslated(TEXT("debug.reload_resourcepacks.message")); MCPacks_Reload(); break; case Profile: TimesFlip(); break;
		case Where: bNow = bPlays && bOpen; if (bNow) { FPlatformApplicationMisc::ClipboardCopy(*FString::Printf(TEXT("/execute in %s run tp @s %.2f %.2f %.2f %.2f %.2f"), *FMCEnvironment::Get().DimensionType(), McX, McY, McZ, McYaw, McPitch)); MCDDebugFeedbackTranslated(TEXT("debug.copy_location.message")); } break;
		case Pie: MCDChart_ToggleProfiler(); break; case Fps: MCDChart_ToggleFps(); break; case Network: MCDChart_ToggleNetwork(); break; case Light: { const TCHAR* const Entry = TEXT("lightmap_texture"); const int32 S = GMCDebugEntries.GetStatus(Entry); const bool bSeen = S == FMCDebugLines::Always || (GMCF3Open && S == FMCDebugLines::WithF3); GMCDebugEntries.SetStatus(Entry, bSeen ? FMCDebugLines::Never : FMCDebugLines::WithF3); GMCF3Open |= !bSeen; break; } case Glass: FlipOption(TEXT("improvedTransparency"), TEXT("debug.improvedTransparency")); break;
		case Entries: { const bool bWas = G.Kind == EKind::DebugOptions; if (G.Kind != EKind::None) G.Close(); if (!bWas) G.Open(EKind::DebugOptions); break; } case Air: bNow = bOpen; if (bNow && G.Kind == EKind::EnvAttributes) { const EKind Under = G.EnvAttrPrevKind; G.Close(); if (Under != EKind::None) G.Open(Under); } else if (bNow) { G.EnvAttrPrevKind = G.Kind; G.Open(EKind::EnvAttributes); } break; default: break;
		}
		bDid |= bNow;
	}
	if (bDid) { McDebugKeyFrame = GFrameCounter; GMCDebugUsedAsModifier |= F3IsText(); }
}
