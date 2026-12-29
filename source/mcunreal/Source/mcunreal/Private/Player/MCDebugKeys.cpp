#include "Player/MCDebugKeys.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Entity/MCEntityPick.h"
#include "Entity/MCEntityStore.h"
#include "Gui/MCChat.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCHud.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCTooltip.h"
#include "HAL/PlatformApplicationMisc.h"
#include "MCUnreal.h"
#include "Net/MCConnection.h"
#include "Player/MCBlockInteractor.h"
#include "Player/MCKeyNames.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Player/MCUnrealPlayerController.h"
#include "World/MCBlockRegistry.h"
#include "World/MCItemModels.h"
#include "World/MCSpecialBlocks.h"

FMCModeWheel GMCGameModeSwitcher; FMCCrashKeys GMCCrashKeys; bool GMCDebugUsedAsModifier = false, GMCChunkBordersOn = false;
namespace
{
struct FMode { int32 Id; const TCHAR* Name; const TCHAR* Item; }; const FMode Modes[] = { { 1, TEXT("gameMode.creative"), TEXT("grass_block") }, { 0, TEXT("gameMode.survival"), TEXT("iron_sword") }, { 2, TEXT("gameMode.adventure"), TEXT("map") }, { 3, TEXT("gameMode.spectator"), TEXT("ender_eye") } };
FString KeyOf(const TCHAR* Action) { const FMCKeyMapping* K = GMCOptions.FindKey(Action); return MCKey_Say(K ? K->Key : FString(TEXT("key.keyboard.unknown"))); }
void Say(const FString& Text, int32 Ink) { FMCRichText T = MCPlainText(MCLang(TEXT("debug.prefix"))); for (FMCTextRun& R : T) { R.bBold = R.bHasColor = true; R.Color = Ink; } T.Append(MCPlainText(TEXT(" ") + Text)); GMCHud.Chat.Add(T, FMCChat::System); }
FString Written(const FNbtTag& T) // a tag as one types it in a command
{
	auto List = [](const TCHAR* Open, const auto& All, auto&& One) { return Open + FString::JoinBy(All, TEXT(","), One) + TEXT("]"); }; switch (T.Type)
	{
	case ENbtType::Byte: return FString::Printf(TEXT("%db"), T.B); case ENbtType::Short: return FString::Printf(TEXT("%ds"), T.S); case ENbtType::Int: return LexToString(T.I); case ENbtType::Long: return FString::Printf(TEXT("%lldL"), T.L); case ENbtType::Float: return FString::Printf(TEXT("%gf"), T.F); case ENbtType::Double: return FString::Printf(TEXT("%gd"), T.D);
	case ENbtType::String: return TEXT("\"") + T.Str.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\"")) + TEXT("\""); case ENbtType::ByteArray: return List(TEXT("[B;"), T.ByteArray, [](uint8 V) { return FString::Printf(TEXT("%db"), (int8)V); }); case ENbtType::IntArray: return List(TEXT("[I;"), T.IntArray, [](int32 V) { return LexToString(V); }); case ENbtType::LongArray: return List(TEXT("[L;"), T.LongArray, [](int64 V) { return FString::Printf(TEXT("%lldL"), V); });
	case ENbtType::List: return List(TEXT("["), T.List, [](const TUniquePtr<FNbtTag>& V) { return V ? Written(*V) : FString(); }); case ENbtType::Compound: { TArray<FString> All; for (const auto& V : T.Compound) if (V.Value) { bool bPlain = V.Key.Len() > 0; for (const TCHAR C : V.Key) bPlain &= FChar::IsAlnum(C) || C == '_' || C == '-' || C == '.' || C == '+'; All.Add((bPlain ? V.Key : TEXT("\"") + V.Key + TEXT("\"")) + TEXT(":") + Written(*V.Value)); } return TEXT("{") + FString::Join(All, TEXT(",")) + TEXT("}"); } default: return FString();
	}
}
void CopyBlock(uint32 State, const FIntVector& At, const FNbtTag* Tag, const TCHAR* Done)
{
	const FMCBlockState* S = GMCBlockRegistry.GetState(State); if (!S) return; TArray<FString> Props; for (const auto& P : S->Props) Props.Add(P.Key + TEXT("=") + P.Value); Props.Sort(); FPlatformApplicationMisc::ClipboardCopy(*(FString::Printf(TEXT("/setblock %d %d %d minecraft:%s"), At.X, At.Y, At.Z, *S->Name) + (Props.Num() ? TEXT("[") + FString::Join(Props, TEXT(",")) + TEXT("]") : FString()) + (Tag ? Written(*Tag) : FString()))); MCDDebugFeedbackTranslated(Done);
}
void CopyThing(const FString& Type, const FVector& At, const FNbtTag* Tag, const TCHAR* Done) { FString S = FString::Printf(TEXT("/summon %s %.2f %.2f %.2f"), *Type, At.X, At.Y, At.Z); if (Tag) { FNbtTag T = *Tag; T.Compound.Remove(TEXT("UUID")); T.Compound.Remove(TEXT("Pos")); S += TEXT(" ") + Written(T); } FPlatformApplicationMisc::ClipboardCopy(*S); MCDDebugFeedbackTranslated(Done); } // a second one cannot have the same number
FNbtTag Known(const FMCEntityRecord& E) // the little that a client knows of it
{
	auto Num = [](float V) { auto T = MakeUnique<FNbtTag>(); T->Type = ENbtType::Float; T->F = V; return T; }; FNbtTag All; All.Type = ENbtType::Compound; auto Way = MakeUnique<FNbtTag>(); Way->Type = ENbtType::List; Way->List.Add(Num(E.Yaw)); Way->List.Add(Num(E.Pitch)); All.Compound.Add(TEXT("Rotation"), MoveTemp(Way)); if (E.IsLiving()) All.Compound.Add(TEXT("Health"), Num(E.Health())); return All;
}
}
void MCDDebugFeedback(const FString& Message) { Say(Message, 0xFFFF55); }
void MCDDebugFeedbackTranslated(const TCHAR* Key) { MCDDebugFeedback(MCLang(Key)); }

void FMCCrashKeys::Begin() { Since = SaidAt = FPlatformTime::Seconds(); bWarned = false; }
void FMCCrashKeys::Tick()
{
	if (!On()) return; const double Now = FPlatformTime::Seconds(), Left = Since + 10 - Now; if (Left < 0) UE_LOG(LogMCUnreal, Fatal, TEXT("Manually triggered debug crash")); if (Now - SaidAt < 1) return; SaidAt = Now; if (bWarned) Say(MCLang(TEXT("debug.crash.warning"), { LexToString(FMath::CeilToInt32(Left)) }), 0xFF5555); else MCDDebugFeedback(MCLang(TEXT("debug.crash.message"), { KeyOf(TEXT("key.debug.modifier")), KeyOf(TEXT("key.debug.crash")) })); bWarned = true;
}
void MCCopyRecreateCommand(UMCConnection& Conn, bool bAddNbt, bool bPullFromServer, const AMCUnrealPlayerController* PC)
{
	const FVector Eye(PC->McX, PC->McY + GMCPlayer.EyeHeight(), PC->McZ); const double Up = FMath::DegreesToRadians(PC->McPitch), Yaw = FMath::DegreesToRadians(PC->McYaw); const FVector Way(-FMath::Sin(Yaw) * FMath::Cos(Up), -FMath::Sin(Up), FMath::Cos(Yaw) * FMath::Cos(Up)); const bool bAsk = bAddNbt && bPullFromServer; double Far = GMCPlayer.AttrEntityRange;
	FMCBlockHit B; const bool bBlock = MCRaycastBlocks(Conn, Eye, Way, GMCPlayer.AttrBlockRange, B); if (bBlock) Far = FMath::Min(Far, FVector::Dist(Eye, FVector(B.PosX + B.CursorX, B.PosY + B.CursorY, B.PosZ + B.CursorZ))); MCEntityPick::FHit H; // whatever is nearer
	if (MCEntityPick::Look(Conn.EntityStore, Eye, Way, Far, H)) { const int32 Eid = H.Eid; const FMCEntityRecord* E = Conn.EntityStore.Entities.Find(Eid); if (!E) return; if (bAsk) Conn.QueryEntityTag(Eid, [&Conn, Eid, Type = E->TypeName, At = E->Pos](const FNbtTag* Tag) { const FMCEntityRecord* Now = Conn.EntityStore.Entities.Find(Eid); CopyThing(Type, Now ? Now->Pos : At, Tag, TEXT("debug.inspect.server.entity")); }); else { const FNbtTag Tag = Known(*E); CopyThing(E->TypeName, E->Pos, bAddNbt ? &Tag : nullptr, TEXT("debug.inspect.client.entity")); } return; }
	if (!bBlock) return; const FIntVector At(B.PosX, B.PosY, B.PosZ); const uint32 State = Conn.GetBlockStateAt(At.X, At.Y, At.Z); if (bAsk) Conn.QueryBlockEntityTag(At.X, At.Y, At.Z, [At, State](const FNbtTag* Tag) { CopyBlock(State, At, Tag, TEXT("debug.inspect.server.block")); }); else CopyBlock(State, At, bAddNbt ? MCSpecial::Data(At) : nullptr, TEXT("debug.inspect.client.block"));
}

void FMCModeWheel::Open(int32 Now, int32 Before) { const int32 Want = Before >= 0 ? Before : Now == 1 ? 0 : 1; At = 0; for (int32 I = 0; I < 4; ++I) if (Modes[I].Id == Want) At = I; bAimed = false; bOpen = true; } // the one before, else creative and survival in turn
void FMCModeWheel::Take(UMCConnection* Conn, int32 Now) { bOpen = false; if (!Conn || !Conn->IsInPlay() || !Conn->IsGameMaster() || Modes[At].Id == Now) return; FMCWriter W; W.WriteVarInt(Modes[At].Id); Conn->SendPlayPacket(0x05, W.Data); }
void UMCMGameModeSwitcherWidget::SetConnection(UMCConnection* In) { Connection = In; }
int32 UMCMGameModeSwitcherWidget::NativePaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle&, bool) const
{
	FMCModeWheel& Wheel = GMCGameModeSwitcher; const UMCConnection* C = Connection.Get(); if (!Wheel.bOpen || !C || !C->IsInPlay() || GMCBootState != EMCBootState::Playing || !MCGui_Load()) return LayerId; const FVector2D Window(MCGui_WindowSize(Out)); const FMCGuiScale S = MCGui_Scale(Window, Window); const int32 Mid = S.GuiW / 2, Y = S.GuiH / 2; FMCGuiList L = MCGui_List(); L.Texture(TEXT("textures/gui/container/gamemode_switcher.png"), Mid - 62, Y - 58, 0, 0, 125, 75, 128, 128);
	FVector2D Mouse(0, 0); const bool bMouse = GEngine && GEngine->GameViewport && GEngine->GameViewport->GetMousePosition(Mouse); const FIntPoint M = bMouse ? FIntPoint((int32)(Mouse.X / S.PerPx), (int32)(Mouse.Y / S.PerPx)) : FIntPoint(-1, -1); if (bMouse && !Wheel.bAimed) { Wheel.bAimed = true; Wheel.Aim = M; } for (int32 I = 0; I < 4; ++I)
	{
		const int32 X = Mid - 59 + 31 * I, Top = Y - 31; if (bMouse && M != Wheel.Aim && M.X >= X && M.X < X + 26 && M.Y >= Top && M.Y < Top + 26) Wheel.At = I; L.Sprite(TEXT("gamemode_switcher/slot"), X, Top, 26, 26); if (Wheel.At == I) L.Sprite(TEXT("gamemode_switcher/selection"), X, Top, 26, 26); L.Item(MCItemModels::IdOf(Modes[I].Item), X + 5, Top + 5);
	}
	FMCRichText Key = MCPlainText(KeyOf(TEXT("key.debug.switchGameMode"))); for (FMCTextRun& R : Key) { R.bHasColor = true; R.Color = 0x55FFFF; } L.Centered(MCPlainText(MCLang(Modes[Wheel.At].Name)), Mid, Y - 51, -1); L.Centered(MCNarrate_Rich(TEXT("debug.gamemodes.select_next"), { Key }), Mid, Y + 5, -1); return MCGui_Paint(L, S, Out, LayerId);
}
