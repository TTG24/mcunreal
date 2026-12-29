#include "Gui/MCHud.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCSkins.h"
#include "Gui/MCChat.h"
#include "Gui/MCDebugOptionsScreen.h"
#include "Gui/MCEffectIcons.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHudState.h"
#include "Gui/MCIme.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCRichText.h"
#include "Gui/MCScreen.h"
#include "Gui/MCScreenOverlays.h"
#include "Gui/MCSpectatorGui.h"
#include "Gui/MCTooltip.h"
#include "MCUnreal.h"
#include "Net/MCChatPackets.h"
#include "Net/MCConnection.h"
#include "Net/MCOwnServer.h"
#include "Net/MCProtocol.h"
#include "Net/MCServerPacks.h"
#include "Net/MCSignedChat.h"
#include "Player/MCAim.h"
#include "Player/MCHand.h"
#include "Player/MCOptions.h"
#include "Player/MCOwnRide.h"
#include "Player/MCPhysics.h"
#include "Render/MCEnter.h"
#include "Render/MCUltraFx.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "Util/MCDice.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"
#include "World/MCParticles.h"
#include "World/MCWorldManager.h"

FMCHud GMCHud; float GMCHudViewX = 0, GMCHudViewY = 0; bool GMCDebug3DCrosshair = false; extern int32 GMCameraType;
FMCRichText MCHud_Text(const FNbtTag& T) { return MCText_Read(T); }
static double NowMs() { return FPlatformTime::Seconds() * 1000; }
static double Opt(const TCHAR* Name) { return GMCOptions.Get(Name); }
static FVector EyesNow() { return GMCPlayer.Pos + FVector(0, GMCPlayer.EyeHeight(), 0); }
bool FMCHud::ScreenOpen() const { return GMCChatOpen || Book.bOpen || Sign.bOpen || bAdvOpen || GMCGameScreens.Kind != FMCGameScreens::EKind::None; }

// ---- packets ----
bool FMCHud::Packet(UMCConnection& C, uint8 Id, FMCReader& R)
{
	using namespace MC264; enum : uint8 { OpenBook = 0x3C, OpenSign = 0x3E, SelectAdvancements = 0x58, UpdateAdvancements = 0x86 }; if (MCChat_Packet(*this, C, Id, R)) return true; auto Text = [](const FNbtTag& T) { return MCHud_Text(T); }; auto Said = [&R] { FNbtTag T; FMCNbt_ReadTag(R, T, true); return MCHud_Text(T); };
	switch (Id)
	{
	case PLAY_CB_BOSS_EVENT: Boss.Read(R, NowMs(), Text); break;
	case PLAY_CB_COOLDOWN: Cooldowns.Read(R); break;
	case PLAY_CB_COMMAND_SUGGESTIONS: Chat.Suggestions(R); break;
	case PLAY_CB_WAYPOINT: Ways.Read(R); break;

	case PLAY_CB_INITIALIZE_BORDER: Border.ReadInitialize(R); break;
	case PLAY_CB_SET_BORDER_CENTER: Border.ReadCenter(R); break;
	case PLAY_CB_SET_BORDER_LERP_SIZE: Border.ReadLerpSize(R); break;
	case PLAY_CB_SET_BORDER_SIZE: Border.ReadSize(R); break;
	case PLAY_CB_SET_BORDER_WARNING_DELAY: Border.ReadWarningDelay(R); break;
	case PLAY_CB_SET_BORDER_WARNING_DISTANCE: Border.ReadWarningDistance(R); break;

	case PLAY_CB_PLAYER_INFO_UPDATE: Tab.ReadUpdate(R, Text); break;
	case PLAY_CB_PLAYER_INFO_REMOVE: Tab.ReadRemove(R); break;
	case PLAY_CB_TAB_LIST: Tab.ReadHeaderFooter(R, Text); break;
	case PLAY_CB_SET_OBJECTIVE: Score.ReadObjective(R, Text); break;
	case PLAY_CB_SET_DISPLAY_OBJECTIVE: Score.ReadDisplay(R); break;
	case PLAY_CB_SET_SCORE: Score.ReadScore(R, Text); break;
	case PLAY_CB_RESET_SCORE: Score.ReadResetScore(R); break;
	case PLAY_CB_SET_PLAYER_TEAM: Score.ReadTeam(R, Text); break;

	case PLAY_CB_CLEAR_TITLES: Titles.Clear(R.ReadBool()); break;
	case PLAY_CB_SET_TITLE_TEXT: Titles.SetTitle(Said()); break;
	case PLAY_CB_SET_SUBTITLE_TEXT: Titles.SetSubtitle(Said()); break;
	case PLAY_CB_SET_ACTION_BAR_TEXT: Titles.SetActionBar(Said(), false); break;
	case PLAY_CB_SET_TITLES_ANIMATION: { const int32 In = R.ReadInt(), Stay = R.ReadInt(); Titles.SetTimes(In, Stay, R.ReadInt()); break; }

	case OpenBook: Book.Read(R.ReadVarInt()); break;
	case OpenSign: { FIntVector At; FMCReader::UnpackBlockPos(R.ReadLong(), At.X, At.Y, At.Z); Book.Drop(); Sign.Open(C, At, R.ReadVarInt() != 0); break; }
	case SelectAdvancements: { const FString Root = R.ReadBool() ? R.ReadUtf() : FString(); AdvScreen.Selected = AdvScreen.Tabs.IndexOfByPredicate([&Root](const FMCAdvTab& T) { return T.Root == Root; }); break; }
	case UpdateAdvancements:
		Advancements.Read(R, Text, [&C](FMCReader& In, int32& ItemId) { ItemId = In.ReadVarInt(); In.ReadVarInt(); FMCEquipItem Rest; return MC_ReadItemPatch(In, &C.Registries, &Rest); });
		for (const FString& New : Advancements.NewToasts) if (const FMCAdvancements::FEntry* E = Advancements.All.Find(New)) { FMCToast T; T.Kind = FMCToast::EKind::Advancement; T.Title = E->Title; T.ItemId = E->IconItem; T.FrameType = E->Type; Toasts.Add(T); } Advancements.NewToasts.Reset(); Tabs(); break;

	case PLAY_CB_SET_ENTITY_LINK: { const int32 Who = R.ReadInt(), Holder = R.ReadInt(); if (Holder) Leash.Add(Who, Holder); else Leash.Remove(Who); if (FMCEntityRecord* E = C.EntityStore.Find(Who)) E->LeashHolder = Holder; break; }
	case PLAY_CB_SET_PASSENGERS:
	{
		const int32 On = R.ReadVarInt(); TArray<int32> Now; for (int32 N = R.ReadVarInt(); N > 0 && R.Remaining() > 0; --N) Now.Add(R.ReadVarInt()); auto Body = [&C](int32 Eid) { return Eid == C.JoinGamePlayerId ? &C.Self : C.EntityStore.Find(Eid); };
		if (FMCEntityRecord* E = C.EntityStore.Find(On)) { for (const int32 Old : E->Passengers) if (FMCEntityRecord* B = Body(Old); B && B->Vehicle == On) B->Vehicle = 0; for (const int32 New : Now) if (FMCEntityRecord* B = Body(New)) B->Vehicle = On; E->Passengers = Now; }
		if (Now.Contains(C.JoinGamePlayerId)) Vehicle = On; else if (Vehicle == On) Vehicle = -1; if (Now.Num()) Passengers.Add(On, MoveTemp(Now)); else Passengers.Remove(On); break;
	}
	default: return false;
	}
	return true;
}

// ---- advancements ----
void FMCHud::Tabs() // a tab for every tree, with where it was scrolled to
{
	const TArray<FMCAdvTab> Old = MoveTemp(AdvScreen.Tabs); const FString Was = Old.IsValidIndex(AdvScreen.Selected) ? Old[AdvScreen.Selected].Root : FString(); AdvScreen.Tabs.Reset(); AdvScreen.Selected = -1; const TMap<FString, FMCAdvancements::FEntry>& All = Advancements.All;
	auto Up = [&All](const FMCAdvancements::FEntry& E) { return E.Parent.IsEmpty() ? nullptr : All.Find(E.Parent); };
	auto Node = [&](const FMCAdvancements::FEntry& E)
	{
		FMCAdvNode N; N.Id = E.Id; N.Title = E.Title; N.Description = E.Description; N.IconItem = E.IconItem; N.Type = E.Type; N.X = FMath::FloorToInt32(E.X * 28); N.Y = FMath::FloorToInt32(E.Y * 27); N.bHidden = E.bHidden; N.bDone = Advancements.IsDone(E); N.Percent = Advancements.Percent(E); const FMCAdvancements::FEntry* P = Up(E); while (P && !P->bDisplay) P = Up(*P); if (P) N.Parent = P->Id;
		if (E.Done.Num() && E.Requirements.Num() > 1) { int32 Met = 0; for (const TArray<FString>& Any : E.Requirements) Met += Any.ContainsByPredicate([&E](const FString& One) { const int64* When = E.Done.Find(One); return When && *When; }); N.ProgressText = FString::Printf(TEXT("%d/%d"), Met, E.Requirements.Num()); } return N;
	};
	for (const auto& Pair : All) if (const FMCAdvancements::FEntry& E = Pair.Value; E.Parent.IsEmpty() && E.bDisplay && E.Background.Len()) { FMCAdvTab T; T.Root = E.Id; T.Background = E.Background; T.Title = E.Title; T.IconItem = E.IconItem; T.Nodes.Add(Node(E)); if (const FMCAdvTab* O = Old.FindByPredicate([&E](const FMCAdvTab& X) { return X.Root == E.Id; })) { T.ScrollX = O->ScrollX; T.ScrollY = O->ScrollY; T.bCentered = O->bCentered; } if (E.Id == Was) AdvScreen.Selected = AdvScreen.Tabs.Num(); AdvScreen.Tabs.Add(MoveTemp(T)); }
	for (const auto& Pair : All) if (const FMCAdvancements::FEntry& E = Pair.Value; !E.Parent.IsEmpty() && E.bDisplay) { const FMCAdvancements::FEntry* Root = &E; while (const FMCAdvancements::FEntry* P = Up(*Root)) Root = P; if (FMCAdvTab* T = AdvScreen.Tabs.FindByPredicate([Root](const FMCAdvTab& X) { return X.Root == Root->Id; })) T->Nodes.Add(Node(E)); } if (AdvScreen.Selected < 0) SelectTab(0);
}
void FMCHud::SelectTab(int32 Id) { if (!AdvScreen.Tabs.IsValidIndex(Id)) return; AdvScreen.Selected = Id; if (Chat.Conn) Chat.Conn->SendSeenAdvancements(AdvScreen.Tabs[Id].Root, false); }
void FMCHud::OpenAdvancements() { AdvScreen.Tabs.Reset(); AdvScreen.Selected = -1; AdvScreen.Fade = 0; AdvScreen.bScrolling = AdvScreen.bClosed = false; Tabs(); bAdvOpen = true; }
void FMCHud::CloseAdvancements() { if (!bAdvOpen) return; bAdvOpen = AdvScreen.bClosed = false; if (Chat.Conn) Chat.Conn->SendSeenAdvancements(FString(), true); if (GMCGameScreens.bAdvFromPause) { GMCGameScreens.bAdvFromPause = false; GMCGameScreens.Open(FMCGameScreens::EKind::Pause); } }

// ---- the player ----
void FMCHud::SelfData(const FMCEntityRecord& E)
{
	enum { Flags = 0, AirLeft = 1, Freezing = 7, BedAt = 14, Hand = 15, Golden = 17 }; auto Set = [&E](int32 Key, auto& To) { if (const FMCMetaValue* V = E.Metadata.Find(Key)) To = V->IntVal; }; int32 Bits = bBurning, Bed = bSleeping; Set(Flags, Bits); bBurning = Bits & 1; Set(AirLeft, Air); Set(Freezing, Frozen); Set(BedAt, Bed); bSleeping = Bed != 0; Set(Hand, MainArm); if (const FMCMetaValue* V = E.Metadata.Find(Golden); V && V->Floats.Num()) Absorption = V->Floats[0];
}
void FMCHud::SetHealth(float New) { const float Was = GMCHudState.Health; GMCHudState.Health = New; if (!bHealthKnown) bHealthKnown = true; else if (New > Was) DamageCooldown = 10; else if (New < Was) Hurt(); }
void FMCHud::SetSlot(int32 Slot, int32 Old, int32 New) { if (Slot >= 36 && Slot <= 45 && New > FMath::Max(0, Old)) Pop[Slot] = 5; }
void FMCHud::SetXp(float Old, float New) { if (Old != New) XpStart = XpStart == MIN_int32 ? MIN_int32 + 1 : GMCHudState.TickCount; } // the first number after joining is no news
FMCRichText FMCHud::ItemName(int32 Slot) const
{
	const FMCHudState::FSlot& S = GMCHudState.Inventory[Slot]; if (S.Count <= 0 || S.ItemId <= 0) return FMCRichText(); static const int32 Rarities[] = { 0xFFFFFF, 0xFFFF55, 0x55FFFF, 0xFF55FF }; FMCTextRun Look; Look.bHasColor = true; Look.Color = Rarities[FMCItemUse::Of(S.ItemId).Rarity()]; Look.bItalic = !S.CustomName.IsEmpty(); return MCRichText_FromLegacy(Look.bItalic ? S.CustomName : MCLang_ItemName(S.ItemId), Look);
}
void FMCHud::Reset(bool bLevelOnly)
{
	Border.Reset(); Passengers.Reset(); MaxHealthOf.Reset(); Leash.Reset(); Vehicle = -1; Portal = PortalO = 0; bHealthKnown = bSleeping = bAdvOpen = Sign.bOpen = false; DamageCooldown = HurtTime = HurtDuration = SleepTimer = Frozen = 0; Air = 300; MainArm = 1; Book.Drop();
	if (!bLevelOnly || GMCGameScreens.Kind != FMCGameScreens::EKind::LevelLoading) GMCGameScreens.Close(); GMCGameScreens.bDisconnected = false; GMCGameScreens.Disconnect.ReconfigSince = -1; if (bLevelOnly) return; // the page that hides a change of world stays
	Boss.Reset(); Titles.Clear(true); Score.Reset(); Tab.Reset(); Ways.Reset(); Cooldowns.Reset(); Toasts.Reset(); if (!bKeepChat) Chat.Reset(); bKeepChat = false; MCChat_ForgetPackets(); FMemory::Memzero(Pop); Absorption = MaxAbsorption = Nausea = NauseaO = 0; Armor = 0; MaxHealth = 20; XpStart = MIN_int32; LastItemId = -1; LastItemName.Empty();
}

// ---- once a tick ----
void FMCHud::PortalTick(UMCConnection& C) // the picture sways more and more in a nether portal, and with nausea
{
	const FBox3d Body = GMCPlayer.Bounds(); auto F = [](double V) { return FMath::FloorToInt32(V); }; bInPortal = false; for (int32 X = F(Body.Min.X); X <= F(Body.Max.X); ++X) for (int32 Y = F(Body.Min.Y); Y <= F(Body.Max.Y); ++Y) for (int32 Z = F(Body.Min.Z); Z <= F(Body.Max.Z); ++Z) if (const FMCBlockState* B = GMCBlockRegistry.GetState(C.GetBlockStateAt(X, Y, Z))) bInPortal |= B->Name == TEXT("nether_portal");
	if (C.PortalCooldown > 0) { if (bInPortal) C.PortalCooldown = 10; bInPortal = false; --C.PortalCooldown; } PortalO = Portal; NauseaO = Nausea;
	if (bInPortal && Portal == 0) { const FMCSoundRef S = MakeShared<FMCSoundInstance>(TEXT("block.portal.trigger"), EMCSoundSource::Ambient, 0.25f, MCSoundManager::Rand() * 0.4f + 0.8f, MCSound_Random().Long()); S->bRelative = true; S->bLinear = false; FMCSoundEngine::Get().Play(S); } Portal = FMath::Clamp(Portal + (bInPortal ? 1 / 80.0f : -1 / 20.0f), 0.0f, 1.0f);
	const FMCLangEffect* Sick = GMCLEffects.FindByPredicate([](const FMCLangEffect& E) { const FMCEffectInfo* I = MCEffect_Info(E.EffectId); return I && FCString::Strcmp(I->Name, TEXT("nausea")) == 0; }); Nausea = FMath::Clamp(Nausea + (Sick && (Sick->Duration < 0 || Sick->Duration > 60) ? 1 / 150.0f : -1 / 20.0f), 0.0f, 1.0f);
}
void FMCHud::LightTick(const UMCWorldManager& World) // the corners of the picture are darker where it is dark
{
	const FMCEnvironment& Env = FMCEnvironment::Get(); const FVector Eye = EyesNow(); const int32 X = FMath::FloorToInt32(Eye.X), Y = FMath::FloorToInt32(Eye.Y), Z = FMath::FloorToInt32(Eye.Z), Night = (int32)(15 - Env.Float(TEXT("minecraft:gameplay/sky_light_level"))); const float Lit = FMath::Max((int32)World.GetBlockLight(X, Y, Z), (int32)World.GetSkyLight(X, Y, Z) - Night) / 15.0f, Least = Env.AmbientLight(); Brightness = FMath::Lerp(Lit / (4 - 3 * Lit), 1.0f, Least); Vignette += (FMath::Clamp(1 - Brightness, 0.0f, 1.0f) - Vignette) / 100;
}
void FMCHud::Tick(UMCConnection& C, UMCWorldManager* World)
{
	using EKind = FMCGameScreens::EKind; Chat.Conn = GMCGameScreens.Conn = GMCGameScreens.InBed.Conn = &C; GMCSignedChat.Tick(C); MCSkin_Tick(); SavingO = Saving; Saving += 0.2f * ((MCOwnServer::Saving() ? 1 : 0) - Saving);
	if (bSleeping && GMCGameScreens.Kind == EKind::None && !GMCChatOpen) { Chat.Open(FString()); GMCGameScreens.Open(EKind::InBed); } else if (!bSleeping && GMCGameScreens.Kind == EKind::InBed) { FString Written; const bool bGoesOn = GMCGameScreens.InBed.PlayerWokeUp(Written); GMCGameScreens.Close(); if (bGoesOn) MCMenu_OpenChat(Written); }
	if (!bPaused) { DamageCooldown = FMath::Max(0, DamageCooldown - 1); HurtTime = FMath::Max(0, HurtTime - 1); } for (int32& P : Pop) P = FMath::Max(0, P - 1); SleepTimer = bSleeping ? FMath::Min(SleepTimer + 1, 100) : SleepTimer > 0 && SleepTimer < 109 ? SleepTimer + 1 : 0; DeathTime = GMCPlayer.bDead ? DeathTime + 1 : 0;
	PortalTick(C); Cooldowns.Tick(); if (GMC264TickRateManager.RunsNormally()) Border.Tick(); MCLang_TickEffects(); Titles.Tick(); MCHudTick20Hz(DamageCooldown > 0); Chat.Tick(); if (World) LightTick(*World);
	const int32 Slot = 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8); const FMCHudState::FSlot& S = GMCHudState.Inventory[Slot]; if (const int32 Id = S.Count > 0 ? S.ItemId : -1; Id != LastItemId || S.CustomName != LastItemName) { LastItemId = Id; LastItemName = S.CustomName; Titles.ShowItemName(ItemName(Slot)); }
	if (const FMCEntityRecord* On = C.EntityStore.Find(Vehicle); On && On->IsLiving()) { constexpr int32 MaxHealthAttribute = 23; float& Most = MaxHealthOf.FindOrAdd(Vehicle); const double* Said = On->Attr.Find(MaxHealthAttribute); Most = Said ? (float)*Said : FMath::Max(Most, On->Health()); }
}

// ---- the picture ----
static void Axes(FMCGuiList& L, int32 W, int32 H, double Fov) // the crosshair of F3: where east, up and south are
{
	const int32 Gui = FMath::Max(MCGui_ScaleNow(), 1); const double Pitch = FMath::DegreesToRadians((double)GMCHudViewX), Yaw = FMath::DegreesToRadians((double)GMCHudViewY), Focus = H / 2.0 / FMath::Tan(FMath::DegreesToRadians(Fov / 2)), Long = 0.01 * Gui; struct FAxis { FVector2D End; double Far; int32 Ink; }; TArray<FAxis> All; const TPair<FVector, int32> Ways[] = { { FVector(-1, 0, 0), 0xFF0000 }, { FVector(0, 1, 0), 0x00FF00 }, { FVector(0, 0, -1), 0x7F7FFF } };
	for (const auto& Way : Ways) { const FVector A = Way.Key * Long, B(A.X * FMath::Cos(Yaw) + A.Z * FMath::Sin(Yaw), A.Y, A.Z * FMath::Cos(Yaw) - A.X * FMath::Sin(Yaw)); const double Up = B.Y * FMath::Cos(Pitch) - B.Z * FMath::Sin(Pitch), Deep = B.Y * FMath::Sin(Pitch) + B.Z * FMath::Cos(Pitch) - 1; All.Add({ FVector2D(-B.X / Deep, Up / Deep) * Focus, Deep, Way.Value }); } All.Sort([](const FAxis& A, const FAxis& B) { return A.Far < B.Far; });
	for (const bool bEdge : { true, false }) for (const FAxis& A : All) { const double Thick = (bEdge ? 2.0 : 1.0) / Gui; const int32 N = FMath::Max(1, FMath::CeilToInt32(A.End.Size() * Gui)); for (int32 I = 0; I <= N; ++I) { const FVector2D P = FVector2D(W, H) / 2 + A.End * I / N; L.Fill(P.X - Thick, P.Y - Thick, P.X + Thick, P.Y + Thick, (int32)0xFF000000 | (bEdge ? 0 : A.Ink)); } }
}
static bool Covers(uint32 Id, const FMCBlockState& B, const FIntVector& At, const FBox3d& View) // the block that the eyes are in fills the view
{
	const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCPhysState& S = D.State(Id); static const TCHAR* const Parts[] = { TEXT("_stairs"), TEXT("_slab"), TEXT("snow"), TEXT("enchanting_table"), TEXT("end_portal_frame"), TEXT("stonecutter") }; if ((B.Flags & GMCBlockModels::MCOF_INVISIBLE) || !D.IsLoaded()) return false; bool bPart = false; for (const TCHAR* P : Parts) bPart |= P[0] == '_' ? B.Name.EndsWith(P) : B.Name == P; if (!bPart) return S.Has(MCPHYS_SUFFOCATING);
	const FMCVoxelShape& V = D.Outline(Id); const FVector O = FVector(At) + (S.Has(MCPHYS_OUTLINE_OFFSET) ? FMCPhysicsData::ShapeOffset(S, At.X, At.Z) : FVector::ZeroVector); for (int32 X = 0; X + 1 < V.C[0].Num(); ++X) for (int32 Y = 0; Y + 1 < V.C[1].Num(); ++Y) for (int32 Z = 0; Z + 1 < V.C[2].Num(); ++Z) if (V.IsFull(X, Y, Z) && FBox3d(O + FVector(V.C[0][X], V.C[1][Y], V.C[2][Z]), O + FVector(V.C[0][X + 1], V.C[1][Y + 1], V.C[2][Z + 1])).Intersect(View)) return true; return false;
}
void FMCHud::Around(FMCOverlayInput& In, const UMCConnection& C, const FMCEntityRecord* Rides, float Partial, float DeltaTicks) const // everything that lies between the world and the eyes
{
	const FVector Feet = FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)Partial); const FBox2D Whole(FVector2D::ZeroVector, FVector2D::UnitVector); In.bVignetteOption = Opt(TEXT("vignette")) != 0; In.VignetteBrightness = Vignette; In.BorderWarning = Border.VignetteBrightness(Feet.X, Feet.Z); In.bFirstPerson = GMCameraType == 0; In.bScoping = GMCHand.bUsing && FMCItemUse::Of(GMCHand.UseItemId).Use == FMCItemUse::Spyglass; Scope = In.bScoping ? FMath::Lerp(Scope, 1.125f, FMath::Min(DeltaTicks / 2, 1.0f)) : 0.5f; In.ScopeScale = Scope;
	if (const FMCHudState::FSlot& Head = GMCHudState.Inventory[5]; Head.Count > 0) // a pumpkin on the head, or what a data pack says
	{
		if (MCItemModels::NameOf(Head.ItemId).EndsWith(TEXT("carved_pumpkin"))) In.CameraOverlayPath = TEXT("misc/pumpkinblur"); if (const FMCPackComps* Own = Head.Ext.Pack.Get(); Own && (Own->bEquip || Own->Gone.Contains(TEXT("equippable")))) { FString Path = Own->EquipSlot == 4 ? Own->Overlay : FString(); int32 At; if (Path.FindChar(':', At)) Path = Path.Mid(At + 1); Path.RemoveFromStart(TEXT("textures/")); Path.RemoveFromEnd(TEXT(".png")); In.CameraOverlayPath = Path; }
	}
	In.TicksFrozen = Frozen; In.PercentFrozen = FMath::Min(Frozen, 140) / 140.0f; MCUltraFx_Frozen(In.PercentFrozen); In.PartialTicks = Partial; In.OPortalEffectIntensity = PortalO; In.PortalEffectIntensity = Portal; In.NauseaIntensity = FMath::Lerp(NauseaO, Nausea, Partial); In.ScreenEffectScale = (float)Opt(TEXT("screenEffectScale")); In.SleepTimer = SleepTimer; In.bAvatarIsSleeping = GMCPlayer.bSleeping; In.bIsSpectator = C.JoinGameGameType == MC264::GT_SPECTATOR;
	if (Rides) { In.bHasVehicle = In.bVehicleShowHealth = true; In.VehicleMaxHealth = MaxHealthOf.FindRef(Vehicle); In.VehicleHealth = Rides->Health(); } In.bOnFire = bBurning; In.FireUv = Whole; In.FireFrame = (int32)(FMCEnvironment::Get().GetGameTime() % 100000); if (GMCPlayer.bEyeInWater) { In.bHasWaterOverlay = true; In.WaterShift = FVector2D(-GMCPlayer.YRot, GMCPlayer.XRot) / 64; In.WaterColor = MCArgbColorFromFloat(0.1f, Brightness, Brightness, Brightness); }
}
static void FindCover(FMCOverlayInput& In, const UMCConnection& C, int32 W, int32 H, float Partial) // the piece of glass in front of the eyes that the camera looks through
{
	if (GMCPlayer.bSpectator) return; constexpr double Near = 0.05; const double Fov = Opt(TEXT("fov")) * 40 + 70, Now = MCFov_ModifyDeathOrFluid(Fov * FMath::Lerp(GMCPlayer.PrevFovMod, GMCPlayer.FovMod, Partial), GMCPlayer.bDead, GMCPlayer.bEyeInWater || GMCPlayer.bEyeInLava, Partial, Opt(TEXT("fovEffectScale"))), High = FMath::Tan(FMath::DegreesToRadians(FMath::Max(Now, Fov) / 2)) * Near;
	const FVector Ahead = MCAim_Way(GMCPlayer.YRot, GMCPlayer.XRot), Side = MCAim_Way(GMCPlayer.YRot + 90, 0), Half = Side.Cross(Ahead).GetAbs() * High + Side.GetAbs() * (High * W / H), Mid = GMCPlayer.CameraPos(Partial) + Ahead * Near; const FBox3d View(Mid - Half, Mid + Half); auto F = [](double V) { return FMath::FloorToInt32(V); };
	for (int32 X = F(View.Min.X); X <= F(View.Max.X); ++X) for (int32 Y = F(View.Min.Y); Y <= F(View.Max.Y); ++Y) for (int32 Z = F(View.Min.Z); Z <= F(View.Max.Z); ++Z) if (const uint32 Id = C.GetBlockStateAt(X, Y, Z); const FMCBlockState* B = Id ? GMCBlockRegistry.GetState(Id) : nullptr) if (Covers(Id, *B, FIntVector(X, Y, Z), View)) { In.bHasBlockOverlay = true; In.BlockOverlayPath = MCParticles::SpriteName(Id); In.BlockUv = FBox2D(FVector2D::ZeroVector, FVector2D::UnitVector); return; }
}
static bool OpensSomething(const UMCConnection& C) // a spectator sees the crosshair only on what they can look into
{
	const FMCAim A = MCAim_From(C, EyesNow(), MCAim_Way(GMCPlayer.YRot, GMCPlayer.XRot)); if (A.Eid >= 0) return A.Type.EndsWith(TEXT("_chest_boat")) || A.Type.EndsWith(TEXT("_chest_raft")) || A.Type.EndsWith(TEXT("chest_minecart")) || A.Type.EndsWith(TEXT("hopper_minecart")); const FMCBlockState* B = A.Block.bHit ? GMCBlockRegistry.GetState(C.GetBlockStateAt(A.Block.PosX, A.Block.PosY, A.Block.PosZ)) : nullptr; if (!B) return false; if (B->Name == TEXT("lectern")) return B->Props.FindRef(TEXT("has_book")) == TEXT("true");
	static const TCHAR* const Pages[] = { TEXT("chest"), TEXT("barrel"), TEXT("shulker_box"), TEXT("furnace"), TEXT("smoker"), TEXT("hopper"), TEXT("dispenser"), TEXT("dropper"), TEXT("brewing_stand"), TEXT("crafting_table"), TEXT("crafter"), TEXT("beacon"), TEXT("enchanting_table"), TEXT("anvil"), TEXT("grindstone"), TEXT("stonecutter"), TEXT("loom"), TEXT("cartography_table"), TEXT("smithing_table"), TEXT("end_portal"), TEXT("end_gateway"), TEXT("nether_portal") }; for (const TCHAR* P : Pages) if (B->Name.EndsWith(P)) return true; return false;
}
void FMCHud::OverGame(FMCGuiList& L, int32 W, int32 H, UMCConnection& C, const FMCOverlayInput& In, double HudFov, float Partial, bool bRides)
{
	const int32 Mode = C.JoinGameGameType; const bool bLives = Mode == MC264::GT_SURVIVAL || Mode == MC264::GT_ADVENTURE; const bool bWatches = Mode == MC264::GT_SPECTATOR, bBar = !bHidden && !bWatches, bCross = !bHidden && GMCameraType == 0 && (!bWatches || OpensSomething(C)); MCOverlays_CameraOverlays(L, W, H, In); GMCDebug3DCrosshair = GMCDebugEntries.IsEnabledByStatus(TEXT("3d_crosshair")); if (bCross) Crosshair(L, W, H); if (GMCDebug3DCrosshair && GMCameraType == 0) Axes(L, W, H, HudFov);
	if (bLives) { const int32 Mount = MCGetVehicleMaxHearts(bRides, In.VehicleMaxHealth); Hearts(L, W, H); if (!Mount) Food(L, W, H); Bubbles(L, W, H, Mount); } MCOverlays_VehicleHealth(L, W, H, In);

	const FVector Feet = FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)Partial), Eye = GMCPlayer.CameraPos(Partial); FMCContextInput X; X.bHasExperience = bLives; X.XpProgress = GMCHudState.XpProgress; X.XpLevel = GMCHudState.XpLevel; X.XpDisplayStartTick = XpStart; X.TickCount = GMCHudState.TickCount; X.bRidingJumpable = GMCOwnRideHud.bJumpable; X.JumpRidingScale = GMCOwnRideHud.JumpScale; X.JumpCooldown = GMCOwnRideHud.Cooldown;
	X.bHasCameraEntity = true; X.CameraUuid = C.GetProfileId(); X.CamX = Feet.X; X.CamY = Feet.Y; X.CamZ = Feet.Z; X.ViewX = Eye.X; X.ViewY = Eye.Y; X.ViewZ = Eye.Z; X.CamYaw = GMCPlayer.YRot; X.CamPitch = GMCPlayer.XRot; X.Fov = 70; X.DepthFar = FMath::Max(FMCEnvironment::Get().RenderDistance * 64.0f, 2048.0f);
	if (Ways.HasWaypoints()) for (const TPair<int32, FMCEntityRecord>& E : C.EntityStore.Entities) if (Ways.Waypoints.ContainsByPredicate([&E](const FMCWaypoint& P) { return P.bIsUuid && P.Id == E.Value.Uuid; })) { const FVector P = E.Value.GetRenderPos(); X.Entities.Add({ E.Value.Uuid, P.X, P.Y + 1.62, P.Z, FMath::FloorToInt32(P.X), FMath::FloorToInt32(P.Y), FMath::FloorToInt32(P.Z) }); } MCContextBar_Draw(L, W, H, X, Ways); // somebody close by is shown where they really are
	if (bBar) Hotbar(L, W, H, Partial); else MCSpectatorGui_Draw(L, W, H, C);
	if (const int32 Alpha = FMath::Min(Titles.ToolHighlightTimer * 256 / 10, 255); Alpha > 0 && Titles.LastItemName.Num()) MCText_OnPlate(L, Titles.LastItemName, (W - L.WidthOf(Titles.LastItemName)) / 2, H - (bLives ? 59 : 45), Alpha << 24 | 0xFFFFFF);
	if (GMCScr.Kind != MC_SCR_INVENTORY || !GMCScr.bSeesEffects) { TArray<FMCEffectView> All; for (const FMCLangEffect& E : GMCLEffects) All.Add({ E.EffectId, E.Duration, E.Amplifier, (E.Flags & 1) != 0, (E.Flags & 4) != 0 }); MCEffects_Draw(L, All, W, false); } Boss.Draw(L, W, H, NowMs());
}
void FMCHud::Notices(FMCGuiList& L, int32 W, int32 H, UMCConnection& C, float Partial) // the scoreboard, titles, the chat and the list of players
{
	const bool bLives = C.JoinGameGameType == MC264::GT_SURVIVAL || C.JoinGameGameType == MC264::GT_ADVENTURE; Score.DrawSidebar(L, W, H, C.GetUsername()); { TGuardValue<int32> NameIsDrawn(Titles.ToolHighlightTimer, 0); Titles.Draw(L, W, H, Partial, bLives); } if (!GMCChatOpen && GMCGameScreens.Kind != FMCGameScreens::EKind::InBed) Chat.Draw(L, W, H, false);
	auto Team = [this](const FString& N) { const FMCPlayerTeam* T = Score.TeamOf(N); return T ? T->Name : FString(); }; auto Named = [this](const FMCTabList::FEntry& E) { FMCRichText T = E.bHasDisplay ? E.Display : Score.NameWithTeam(E.Name, MCPlainText(E.Name)); if (E.GameMode == MC264::GT_SPECTATOR) for (FMCTextRun& R : T) R.bItalic = true; return T; };
	const FString* List = Score.DisplayObjectives.Find(0); int32 Players = 0; for (const FMCTabList::FEntry& E : Tab.Entries) Players += E.bListed; const bool bAlone = GMCServerPacks.ServerKey == MCOwnWorldKey() && Players <= 1 && !List; Tab.SetVisible(bTab && !bAlone, Team, Named); if (Tab.bVisible) Tab.Draw(L, W, H, bOnline, Score, List, GMCHudState.TickCount, Team, Named);
}
void FMCHud::Pages(FMCGuiList& L, int32 W, int32 H)
{
	const int32 Mx = FMath::FloorToInt32(MouseX), My = FMath::FloorToInt32(MouseY); if (GMCChatOpen) Chat.DrawScreen(L, W, H, NowMs()); if (Book.bOpen) Book.Draw(L, W, H, Mx, My, NowMs()); if (Sign.bOpen) { Sign.GuiWidth = W; if (double X = 0, Y = 0; FMCBoxInput::Dragged(&Sign, L, X, Y) && !Sign.bOnDone) Sign.DragTo(X, H); Sign.Draw(L, W, H, [](const FString& Key) { return MCLang(*Key); }); }
	if (bAdvOpen && AdvScreen.bClosed) CloseAdvancements(); if (bAdvOpen) { L.MenuBackground(W, H); AdvScreen.Draw(L, W, H, Mx, My); }
}
void FMCHud::Draw(FMCGuiList& L, int32 W, int32 H, UMCConnection& C, float Partial, float DeltaTicks)
{
	const int32 First = L.Ops.Num(); const float Arrived = MCEnter_Hud(); TGuardValue<bool> Arriving(bHidden, bHidden || Arrived < 0.01f); MCIme_Listen(); const FMCEntityRecord* Rides = C.EntityStore.Find(Vehicle); if (Rides && !Rides->IsLiving()) Rides = nullptr;
	FMCOverlayInput In; Around(In, C, Rides, Partial, DeltaTicks); FindCover(In, C, W, H, Partial); const double HudFov = MCFov_ModifyDeathOrFluid(70, GMCPlayer.bDead, GMCPlayer.bEyeInWater || GMCPlayer.bEyeInLava, Partial, Opt(TEXT("fovEffectScale")));
	MCOverlays_DrawEyeQuads(L, W, H, In, (float)HudFov); if (!bHidden) OverGame(L, W, H, C, In, HudFov, Partial, Rides != nullptr); MCOverlays_Sleep(L, W, H, In); if (!bHidden) Notices(L, W, H, C, Partial); Pages(L, W, H); MCEnter_Fade(L, First, Arrived); GMCGameScreens.Draw(L, W, H, MouseX, MouseY);
	if (const int32 Alpha = Opt(TEXT("showAutosaveIndicator")) == 1 ? FMath::FloorToInt32(255 * FMath::Clamp(FMath::Lerp(SavingO, Saving, DeltaTicks), 0.0f, 1.0f)) : 0; Alpha > 0) { const FMCRichText T = MCPlainText(MCLang(TEXT("menu.savingLevel"))); MCText_OnPlate(L, T, W - L.WidthOf(T) - 5, H - 14, Alpha << 24 | 0xFFFFFF); }
	TArray<FString> Heard; Toasts.Tick(NowMs(), Heard); for (const FString& S : Heard) MCSoundManager::PlayUi(S, 1, 1);

	static IConsoleVariable* Words = IConsoleManager::Get().RegisterConsoleVariable(TEXT("mc.showSubtitles"), 0, TEXT("Options: Show Subtitles")); if (!FMCSoundEngine::Get().OnPlay) FMCSoundEngine::Get().OnPlay = [](const FMCSoundInstance& S, const FString& Key, float Range) { if (Key.Len() && Words->GetInt()) GMCHud.Subs.Play(MCPlainText(MCLang(*Key)), S.Pos, Range, NowMs(), S.bLooping); };
	const bool bInGame = GMCScr.Kind != MC_SCR_CLOSED || Sign.bOpen || Book.bOpen || GMCGameScreens.Kind == FMCGameScreens::EKind::BlockForm; if (Words->GetInt() && (bInGame || (!bHidden && !ScreenOpen()))) Subs.Draw(L, W, H, NowMs(), GMCPlayer.CameraPos(Partial), MCAim_Way(GMCPlayer.YRot, GMCPlayer.XRot), MCAim_Way(GMCPlayer.YRot, GMCPlayer.XRot - 90));
}
