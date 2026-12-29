#include "Algo/AnyOf.h"
#include "Entity/MCEntityStore.h"
#include "Generated/MCItemIcons.generated.h"
#include "Gui/MCBlockForms.h"
#include "Gui/MCDeathScreen.h"
#include "Gui/MCHud.h"
#include "Gui/MCStackFacts.h"
#include "Gui/MCMenuRules.h"
#include "MCUnreal.h"
#include "Net/MCConnection.h"
#include "Player/MCActions.h"
#include "Player/MCBlockRules.h"
#include "Player/MCDoer.h"
#include "Player/MCEntityPlace.h"
#include "Player/MCHand.h"
#include "Player/MCMobTouch.h"
#include "Player/MCOwnRide.h"
#include "Player/MCPhysics.h"
#include "Player/MCPlaceState.h"
#include "Player/MCStackParts.h"
#include "Player/MCToolUse.h"
#include "Player/MCUnrealPlayerController.h"
#include "Entity/MCBabyDims.h"
#include "Sound/MCSoundManager.h"
#include "World/MCAmbientParticles.h"
#include "World/MCBlockRegistry.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"
#include "World/MCParticles.h"
#include "World/MCSpecialBlocks.h"
#include "World/MCWorldManager.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);
static const FIntVector Sides[] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };

uint32 FMCClicked::With(const TCHAR* K, const FString& V) const { TMap<FString, FString> Now = Props; Now.Add(K, V); const uint32 S = MCPlace_StateOf(Name, Now); return S == MAX_uint32 ? State : S; }
FMCClicked FMCDoer::Clicked(const FIntVector& B) const { FMCClicked Out; Out.At = B; Out.State = At(B); Out.Block = GMCBlockRegistry.GetState(Out.State); if (Out.Block) { Out.Name = Out.Block->Name; Out.Props = Out.Block->Props; } return Out; }
bool FMCDoer::Bite() const // of a cake
{
	if (GMCHudState.Food >= 20 && !bFree) return false; GMCHudState.Food = FMath::Clamp(GMCHudState.Food + 2, 0, 20); GMCHudState.Saturation = FMath::Clamp(GMCHudState.Saturation + 0.4f, 0.0f, (float)GMCHudState.Food); return true;
}

// ---- the pages of the blocks that operators use ----
void FMCDoer::OpenPage(const FMCAim& A) const
{
	if (A.Eid >= 0 || !A.Block.bHit || !C.IsGameMaster() || GMCGameScreens.Kind != FMCGameScreens::EKind::None) return; const FMCClicked B = Clicked(A.Cell()); const FNbtTag* Stored = MCSpecial::Data(B.At); const FNbtTag Empty; const FNbtTag& Data = Stored ? *Stored : Empty;
	if (B.Name.EndsWith(TEXT("command_block"))) { const FNbtTag* Auto = Data.Type == ENbtType::Compound ? Data.Find(TEXT("auto")) : nullptr; GMCGameScreens.OpenForm(MCForm_Command(&C, Data, B.At, B.Name.StartsWith(TEXT("repeating")) ? 1 : B.Name.StartsWith(TEXT("chain")) ? 0 : 2, B.On(TEXT("conditional")), Auto && Auto->B != 0)); }
	else if (B.Name == TEXT("structure_block")) GMCGameScreens.OpenForm(MCForm_Structure(Data, B.At)); else if (B.Name == TEXT("jigsaw")) { const FString Looks = B.Prop(TEXT("facing")); GMCGameScreens.OpenForm(MCForm_Jigsaw(Data, B.At, Looks == TEXT("up") || Looks == TEXT("down"))); }
	else if (B.Name == TEXT("test_block")) GMCGameScreens.OpenForm(MCForm_Test(Data, B.At)); else if (B.Name == TEXT("test_instance_block")) GMCGameScreens.OpenForm(MCForm_TestInstance(Data, B.At));
}

// ---- entities ----
bool FMCDoer::OnEntity(const FMCAim& A, int32 Hand)
{
	const FMCEntityRecord* E = C.EntityStore.Find(A.Eid); if (!MCAct_WithinBorder(FMath::FloorToInt32(A.Feet.X), 0, FMath::FloorToInt32(A.Feet.Z))) return true; const FVector On = A.Point - A.Feet; C.SendInteract(A.Eid, (uint8)Hand, On.X, On.Y, On.Z, GMCPlayer.bCrouching); if (!E || MCStack_Cools(MCHandItem(Hand))) return false;
	const FMCTouch T = MCMobTouch(C, *E, MCHandItem(Hand), Hand, GMCPlayer.bCrouching); UE_LOG(LogMCNoise, Log, TEXT("TOUCH %s with %s: %d"), *E->TypeName, *Item(Hand), (int32)T.Result); if (T.Result == EMCTouch::Pass) return false;
	if (T.Sound) { const bool bFoe = T.Source == 2; MCSoundManager::Play(T.Sound, bFoe ? EMCSoundSource::Hostile : EMCSoundSource::Players, T.Source ? E->GetRenderPos() : GMCPlayer.Pos, 1, bFoe ? FMath::FRandRange(0.8f, 1.2f) : 1.0f); } if (T.bTakesOne) TakeOne(Hand); if (T.Result != EMCTouch::Success) return true;
	if (E->TypeName.EndsWith(TEXT("command_block_minecart"))) GMCGameScreens.OpenMinecartCommand(&C, A.Eid); Swing(Hand); return true;
}

// ---- what a block does by itself when it is clicked ----
void FMCDoer::Sign(const FMCClicked& B, int32 Hand) const
{
	const FNbtTag* Data = MCSpecial::Data(B.At); const FNbtTag* Wax = Data ? Data->Find(TEXT("is_waxed")) : nullptr; TMap<FString, FString> Props = B.Props; Props.Add(TEXT("waxed"), Wax && Wax->B ? TEXT("true") : TEXT("false")); Props.Add(TEXT("maybuild"), bAdventure ? TEXT("false") : TEXT("true"));
	if (const FMCToolUse Done = MCToolUse_On(Item(Hand), B.Name, Props, nullptr); Done.bSuccess && Done.bSwing) Swing(Hand);
}
static void Smoke(const FMCClicked& B) // from the wicks of candles that go out
{
	static const TArray<FVector> Wicks[] = { { { 0.5, 0.5, 0.5 } }, { { 0.375, 0.4375, 0.5 }, { 0.625, 0.5, 0.4375 } }, { { 0.5, 0.3125, 0.625 }, { 0.375, 0.4375, 0.5 }, { 0.5625, 0.5, 0.4375 } }, { { 0.4375, 0.3125, 0.5625 }, { 0.625, 0.4375, 0.5625 }, { 0.375, 0.4375, 0.375 }, { 0.5625, 0.5, 0.375 } } }; static const TArray<FVector> OnCake = { { 0.5, 1, 0.5 } };
	for (const FVector& W : B.Name.EndsWith(TEXT("_cake")) ? OnCake : Wicks[FMath::Clamp(B.Num(TEXT("candles")), 1, 4) - 1]) MCParticles::Add(TEXT("smoke"), FVector(B.At) + W, FVector(0, 0.1, 0));
}
EMCBlockTouch FMCDoer::Touch(const FMCClicked& B, const FMCBlockHit& H, int32 Hand) // changes the block at once where the player sees it
{
	using E = EMCBlockTouch; const FString& N = B.Name; const FString With = Item(Hand); const FStack& S = MCHandItem(Hand); const bool bMain = Hand == 0; auto Is = [&N](const TCHAR* End) { return N.EndsWith(End); }; auto Set = [&](const TCHAR* K, const FString& V) { Put(B.At, B.With(K, V)); return E::Success; }; auto Flip = [&](const TCHAR* K) { return Set(K, B.On(K) ? TEXT("false") : TEXT("true")); };
	const bool bCandle = Is(TEXT("candle")), bCandleCake = Is(TEXT("candle_cake")), bGoesOut = (bCandle || bCandleCake) && With.IsEmpty() && B.On(TEXT("lit")) && (bCandleCake ? H.CursorY > 0.5f : !bAdventure); if (bMain && (bGoesOut || !(bCandle || bCandleCake)) && !(N == TEXT("comparator") && bAdventure)) MCSoundManager::BlockUse(B.At, B.State);
	if (N.StartsWith(TEXT("bee")) && With == TEXT("glass_bottle") && B.Num(TEXT("honey_level")) >= 5) MCSoundManager::Play(TEXT("item.bottle.fill"), EMCSoundSource::Blocks, GMCPlayer.Pos); if (Is(TEXT("_sign"))) { Sign(B, Hand); return E::Consume; }

	// with something in the hand
	if (N == TEXT("cake") && With.EndsWith(TEXT("candle")) && !B.Num(TEXT("bites"))) { MCSoundManager::Play(TEXT("block.cake.add_candle"), EMCSoundSource::Blocks, B.Middle()); Put(B.At, MCPlace_StateOf(With + TEXT("_cake"), {})); TakeOne(Hand); return E::Success; }
	if (N == TEXT("flower_pot") || N.StartsWith(TEXT("potted_"))) { const bool bEmpty = N == TEXT("flower_pot"); if (const uint32 Filled = With.IsEmpty() ? MAX_uint32 : MCPlace_StateOf(TEXT("potted_") + With, {}); Filled != MAX_uint32) { if (!bEmpty) return E::Consume; Put(B.At, Filled); TakeOne(Hand); return E::Success; } if (!bMain) return E::Pass; if (bEmpty) return E::Consume; Put(B.At, MCPlace_StateOf(TEXT("flower_pot"), {})); return E::Success; }
	if (N == TEXT("composter") && B.Num(TEXT("level")) < 8) { static const int32 Rots = MCMenu_CompId(TEXT("compostable")); return MCStackFacts_Kind(With).Contains(Rots) ? E::Success : E::Pass; }
	if (N == TEXT("jukebox") && !B.On(TEXT("has_record"))) { const FMCPackComps* Own = S.Ext.Pack.Get(); const TCHAR* Song = TEXT("jukebox_playable"); return !With.IsEmpty() && (Own && Own->Has.Contains(Song) ? true : With.StartsWith(TEXT("music_disc_")) && !(Own && Own->Gone.Contains(Song))) ? E::Success : E::Pass; }

	static const TCHAR* const Moves[] = { TEXT("_door"), TEXT("_trapdoor"), TEXT("_fence_gate"), TEXT("_button"), TEXT("_bed") }; const bool bOwn = bCandle || bCandleCake || N == TEXT("cake") || N == TEXT("composter") || N == TEXT("jukebox") || N == TEXT("repeater") || N == TEXT("comparator") || Algo::AnyOf(Moves, Is); if (!bOwn) return MCBlockTouch(C, N, B.Props, S, Hand, H, !bAdventure, (FMCGameplayData::Get().Item(S.ItemId).Flags & FMCItemInfo::BlockItem) != 0);
	if (!bMain || N.StartsWith(TEXT("iron_"))) return E::Pass; // the rest needs only a hand, and that is the main one

	if (bGoesOut) { Smoke(B); return Set(TEXT("lit"), TEXT("false")); } if (bCandle || (bCandleCake && (With == TEXT("flint_and_steel") || With == TEXT("fire_charge")))) return E::Pass;
	if (N == TEXT("cake") || bCandleCake) { if (!Bite()) return With.IsEmpty() && !bCandleCake ? E::Consume : E::Pass; const int32 Bites = B.Num(TEXT("bites")) + 1; Put(B.At, Bites > 6 ? 0 : MCPlace_StateOf(TEXT("cake"), { { TEXT("bites"), FString::FromInt(Bites) } })); return E::Success; }
	if (N == TEXT("jukebox")) return E::Success; if (N == TEXT("composter")) { MCSoundManager::Play(TEXT("block.composter.empty"), EMCSoundSource::Blocks, B.Middle()); return Set(TEXT("level"), TEXT("0")); } if (Is(TEXT("_bed"))) return E::Server; if (Is(TEXT("_button"))) return B.On(TEXT("powered")) ? E::Consume : Set(TEXT("powered"), TEXT("true"));
	if (N == TEXT("repeater")) return bAdventure ? E::Pass : Set(TEXT("delay"), FString::FromInt(B.Num(TEXT("delay")) % 4 + 1)); if (N == TEXT("comparator")) return bAdventure ? E::Pass : Set(TEXT("mode"), B.Prop(TEXT("mode")) == TEXT("subtract") ? TEXT("compare") : TEXT("subtract")); if (Is(TEXT("_trapdoor"))) return Flip(TEXT("open"));
	if (Is(TEXT("_door"))) { const FMCClicked Other = Clicked(B.At + FIntVector(0, B.Prop(TEXT("half")) == TEXT("upper") ? -1 : 1, 0)); if (Other.Name == N) Put(Other.At, Other.With(TEXT("open"), B.On(TEXT("open")) ? TEXT("false") : TEXT("true"))); return Flip(TEXT("open")); }
	static const TCHAR* const Ways[] = { TEXT("south"), TEXT("west"), TEXT("north"), TEXT("east") }; const int32 Mine = FMath::FloorToInt32(Player.McYaw / 90 + 0.5f) & 3; FMCClicked Gate = B; if (!B.On(TEXT("open")) && B.Prop(TEXT("facing")) == Ways[(Mine + 2) & 3]) Gate.Props.Add(TEXT("facing"), Ways[Mine]); // a gate opens away from the player
	Put(B.At, Gate.With(TEXT("open"), B.On(TEXT("open")) ? TEXT("false") : TEXT("true"))); return E::Success;
}

// ---- what the item does to the block ----
bool FMCDoer::Tool(const FMCClicked& B, const FMCBlockHit& H, int32 Hand, bool bMay)
{
	const FStack& S = MCHandItem(Hand); const FString With = Item(Hand); const bool bDouses = With.EndsWith(TEXT("_shovel")) && B.Name.EndsWith(TEXT("campfire")) && !GMCPlayer.bCrouching; if (!bMay && !bDouses) return false; const FString& Dim = C.JoinGameSpawnDimension; const FMCRuleWorld Rules = MCBlockRules::World(C, World());
	FMCToolTarget T; T.World = &Rules; T.Pos = B.At; T.Face = H.Face; T.bSneaking = GMCPlayer.bCrouching; T.bBlockingIntent = Hand == 0 && !GMCPlayer.bCrouching && FMCItemUse::OfSlot(MCHandItem(1)).Use == FMCItemUse::Block; T.bPortalDimension = Dim == TEXT("minecraft:overworld") || Dim == TEXT("minecraft:the_nether");
	static const int32 Turns = MCMenu_CompId(TEXT("block_transformer")); TArray<uint8> Bytes; bool bGone = false; if (S.Ext.Patch.Num() && Turns >= 0 && MCMenu_PatchValue(S.Ext.Patch, Turns, Bytes, bGone)) { FMCReader R(Bytes.GetData(), Bytes.Num()); T.Transformer = bGone ? FString(TEXT("-")) : MCEntity_RegistryName(TEXT("minecraft:block_transformer"), R.ReadVarInt()); }
	const FMCToolUse Use = MCToolUse_On(With, B.Name, B.Props, &T); if (Use.bFail || !Use.bSuccess) return Use.bFail; UE_LOG(LogMCNoise, Log, TEXT("TOOLUSE %s on %s"), *With, *B.Name); const bool bPair = B.Name.EndsWith(TEXT("copper_chest")) && B.Props.Contains(TEXT("type")) && B.Prop(TEXT("type")) != TEXT("single");
	if (!Use.Sound.IsEmpty()) for (int32 I = 0; I < (Use.bHalfSound && bPair ? 2 : 1); ++I) MCSoundManager::Play(Use.Sound, EMCSoundSource::Blocks, B.Middle());
	if (Use.LevelEvent)
	{
		auto Show = [&](const FIntVector& At_) { MCSoundManager::OnLevelEvent(Use.LevelEvent, 0, At_.X, At_.Y, At_.Z, false, At(At_)); }; Show(B.At); static const TCHAR* const Round[] = { TEXT("north"), TEXT("east"), TEXT("south"), TEXT("west") }; static const FIntVector Next[] = { { 0, 0, -1 }, { 1, 0, 0 }, { 0, 0, 1 }, { -1, 0, 0 } };
		if (Use.bChestHalf && bPair) for (int32 I = 0; I < 4; ++I) if (B.Prop(TEXT("facing")) == Round[I]) Show(B.At + Next[(I + (B.Prop(TEXT("type")) == TEXT("left") ? 1 : 3)) & 3]);
	}
	if (!Use.NewBlock.IsEmpty() || Use.KeepProps.Num()) { TMap<FString, FString> Props = B.Props; Props.Append(Use.KeepProps); if (const uint32 New = MCPlace_StateOf(Use.NewBlock.IsEmpty() ? B.Name : Use.NewBlock, Props); New != MAX_uint32) Put(B.At, New); } if (Use.RelState) Put(B.At + Sides[FMath::Min<int32>(H.Face, 5)], Use.RelState);
	const bool bTakes = !bFree && (Use.Consume >= 0 ? Use.Consume > 0 && MCMenu_MaxStack(S) > 1 : With == TEXT("honeycomb") || With == TEXT("fire_charge")), bDips = bFree || (bTakes && S.Count > 1); if (bTakes) TakeOne(Hand); if (Use.bSwing) { Swing(Hand); if (bDips) GMCHand.ItemUsed(Hand); } return true;
}
int32 FMCDoer::OtherItem(const FMCClicked& B, const FMCBlockHit& H, int32 Hand, uint32& Becomes) const // things that become entities or mark a block: 1 done, -1 no and nothing else, 0 it is none of them
{
	const FString With = Item(Hand); const FStack& S = MCHandItem(Hand);
	if (With == TEXT("end_crystal"))
	{
		const FIntVector Up = B.At + FIntVector(0, 1, 0); if ((B.Name != TEXT("obsidian") && B.Name != TEXT("bedrock")) || !MCBlockRules::Air(At(Up))) return -1; const FBox3d Room(FVector(Up), FVector(Up) + FVector(1, 2, 1)); auto In = [&Room](const FBox3d& Box) { return Box.Min.X < Room.Max.X && Box.Max.X > Room.Min.X && Box.Min.Y < Room.Max.Y && Box.Max.Y > Room.Min.Y && Box.Min.Z < Room.Max.Z && Box.Max.Z > Room.Min.Z; };
		if (!GMCPlayer.bSpectator && In(GMCPlayer.Bounds())) return -1; for (const auto& Pair : C.EntityStore.Entities) { const FVector P = Pair.Value.GetRenderPos(); if (FVector::DistSquared(P, Room.GetCenter()) > 4096) continue; const FVector2f Size = MCEntity_Box(Pair.Value); const FVector Half(Size.X / 2, 0, Size.X / 2); if (In(FBox3d(P - Half, P + Half + FVector(0, Size.Y, 0)))) return -1; } TakeOne(Hand); return 1;
	}
	if (With == TEXT("potion")) // of water makes mud
	{
		const int32 Id = S.Ext.PotionId; const FString Kind = MCEntity_RegistryName(TEXT("minecraft:potion"), Id); if (H.Face == 0 || Id < 0 || !(Kind.IsEmpty() ? Id == 0 : Kind == TEXT("minecraft:water")) || !MCBlockRules::HasTag(B.State, TEXT("convertible_to_mud"))) return 0; Becomes = MCPlace_StateOf(TEXT("mud"), {}); TakeOne(Hand); return 1;
	}
	if (With == TEXT("compass") && B.Name == TEXT("lodestone")) { FStack Tuned = S; Tuned.Count = 1; Tuned.Ext.bLodestone = Tuned.Ext.bLodestoneTarget = true; Tuned.Ext.LodestoneDim = C.JoinGameSpawnDimension; Tuned.Ext.Lodestone = B.At; Turn(Hand, Tuned); return 1; }
	if (With.EndsWith(TEXT("_cushion"))) return MCBlockRules::CushionPlaces(MCBlockRules::World(C, nullptr), GMCPlayer.Pos + FVector(0, GMCPlayer.EyeHeight(), 0), B.At, H.Face, FVector(B.At) + FVector(H.CursorX, H.CursorY, H.CursorZ)) ? 1 : -1;
	const EMCEntityPlace Put_ = MCEntityPlace_UseOn(C, With, H); if (Put_ == EMCEntityPlace::SuccessShrink) TakeOne(Hand); return Put_ == EMCEntityPlace::Stop ? -1 : Put_ == EMCEntityPlace::Pass ? 0 : 1;
}
bool FMCDoer::Place(FMCBlockHit H, int32 Hand)
{
	const FString With = Item(Hand); FMCPlaced New; if (!MCPlace_Predict(C, World(), H, With, Hand, New)) { UE_LOG(LogMCNoise, Log, TEXT("PLACED nothing: %s does not fit"), *With); return false; } for (const FMCPlaced::FChange& One : New.Blocks) Put(One.Pos, One.State); const bool bSnow = With == TEXT("powder_snow_bucket");
	MCSoundManager::ExpectPlacement(New.Pos, 1, bSnow ? TEXT("item.bucket.empty_powder_snow") : TEXT("")); MCSoundManager::OnBlockUpdate(New.Pos.X, New.Pos.Y, New.Pos.Z, New.State - 1, New.State); if (!bFree) { if (bSnow) { FStack Bucket; Bucket.ItemId = MCItemModels::IdOf(TEXT("bucket")); Bucket.Count = 1; Stack(Hand) = Bucket; } else TakeOne(Hand); }
	UE_LOG(LogMCNoise, Log, TEXT("PLACED %s at (%d,%d,%d) state %u, %d blocks"), *With, New.Pos.X, New.Pos.Y, New.Pos.Z, New.State, New.Blocks.Num()); return true;
}
bool FMCDoer::OnBlock(const FMCBlockHit& H, int32 Hand)
{
	const FMCClicked B = Clicked(FIntVector(H.PosX, H.PosY, H.PosZ)); if (!MCAct_WithinBorder(B.At.X, B.At.Y, B.At.Z)) return true; C.SendUseItemsOn(H.PosX, H.PosY, H.PosZ, (int8)H.Face, (uint8)Hand, H.CursorX, H.CursorY, H.CursorZ, H.bInside, false, C.BeginPredictedAction()); const FString With = Item(Hand); const FMCGameplayData& Data = FMCGameplayData::Get();
	if (!Sneaks())
	{
		if (!B.Name.EndsWith(TEXT("campfire")) || With.EndsWith(TEXT("_shovel"))) MCAmbientParticles::BlockUse(B.At.X, B.At.Y, B.At.Z, B.State);
		if (Data.HasUseAction(B.State)) if (const EMCBlockTouch T = Touch(B, H, Hand); T != EMCBlockTouch::Pass) { UE_LOG(LogMCNoise, Log, TEXT("BLOCKTOUCH %s hand %d: %d"), *B.Name, Hand, (int32)T); if (T == EMCBlockTouch::Success) Swing(Hand); return true; }
	}
	const FStack Before = MCHandItem(Hand); if (With.IsEmpty() || MCStack_Cools(Before)) return false; const bool bMay = !bAdventure || MCStack_WorksOn(Before, B.State, true); if (Tool(B, H, Hand, bMay)) return true; const uint8 How = FMCItemUse::OfSlot(Before).Use;
	if (bMay)
	{
		uint32 Becomes = 0; if (const int32 Did = OtherItem(B, H, Hand, Becomes)) { if (Did > 0) { if (Becomes) Put(B.At, Becomes); Swing(Hand); if (const FStack& Left = MCHandItem(Hand); bFree || (Left.Count > 0 && Left.Count != Before.Count)) GMCHand.ItemUsed(Hand); } return true; }
		const FMCItemInfo& I = Data.Item(Before.ItemId); if ((I.Flags & FMCItemInfo::BlockItem) && !MCPlace_OnFluid(With))
		{
			if (Place(H, Hand)) { Swing(Hand); if (bFree || (MCHandItem(Hand).Count > 0 && Item(Hand) == With)) GMCHand.ItemUsed(Hand); return true; }
			if ((How == FMCItemUse::Eat || How == FMCItemUse::Drink) && (!(I.Flags & FMCItemInfo::Food) || (I.Flags & FMCItemInfo::AlwaysEdible) || GMCHudState.Food < 20 || bFree)) GMCHand.StartUse(Hand); return true; // berries and carrots that cannot be planted here are eaten
		}
	}
	if (How != FMCItemUse::Brush) return false; GMCHand.StartUse(Hand); return true;
}
void FMCDoer::Use()
{
	if (Act.bDestroying) return; Act.RightClickDelay = 4; if (GMCOwnRideHud.bHandsBusy) return; const FMCAim A = Aim(); if (!Sneaks()) OpenPage(A);
	for (int32 Hand = 0; Hand < 2; ++Hand) { if (A.Eid >= 0 ? OnEntity(A, Hand) : A.Block.bHit && OnBlock(A.Block, Hand)) return; const FStack Before = MCHandItem(Hand); const EMCUsed Did = InAir(Hand); if (Did == EMCUsed::Swing && FMCItemUse::OfSlot(Before).UseTicks <= 0) MCAct_AfterUse(Before); if (Finish(Hand, Did)) return; }
}
