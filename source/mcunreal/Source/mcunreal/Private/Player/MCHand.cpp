#include "Player/MCHand.h"
#include "Net/MCRegistryData.h"
#include "World/MCPackItems.h"
#include "MCUnreal.h"
#include "Entity/MCGpuModels.h"
#include "Render/MCLook.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCEntityEvents.h" // MCKineticHit_Ticks
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCSpearAnim.h"
#include "Entity/MCVisualCtx.h" // MCVis_Quad: map pixels, background and decoration quads (Q81)
#include "Generated/MCFont.generated.h" // mcfont glyph atlas for decoration name text (MapRenderer.java:66-77)
#include "Gui/MCHud.h" // MCHud_Text: decoration name component -> runs (MapRenderer.java:66-68)
#include "Gui/MCGuiOps.h" // FMCRichText / FMCTextRun
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/Engine.h"         // GEngine->GameViewport->Viewport->GetSizeXY (MCEntityDecals.cpp:63 precedent), window aspect for the totem pose
#include "Engine/GameViewportClient.h" // UGameViewportClient complete type (MCEntityActor.cpp:90)
#include "Net/MCConnection.h"      // UMCConnection::JoinGamePlayerId: the compass seed's player id (FirstPersonHandsAndItems.java:92)
#include "Player/MCActions.h"
#include "Player/MCCameraFx.h"     // FMCCameraFx::ScreenEffectPose: the totem fly pose (ScreenEffectRenderer.java:71-98)
#include "Player/MCPhysics.h"
#include "ProceduralMeshComponent.h"
#include "Sound/MCSoundLoops.h"    // MCSound_Connection
#include "Sound/MCSoundManager.h"
#include "World/MCParticleHooks.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"
#include "World/MCMapStore.h" // Q81: FMCMap, MCMap_Find, MCMap_Pixels (GMCMaps store, fed by the 0x35 packet)

FMCHand GMCHand;
static int32 GMCHand_OwnEid() { const UMCConnection* C = MCSound_Connection(); return C ? C->JoinGamePlayerId : 0; }

// The seed CompassAngleState.calculate gets (CompassAngleState.java:41). MCItemViewId sets it per call because the header's
// CompassTo/FTarget signatures are fixed: first person seed = player.getId() + displayContext.ordinal()
// (FirstPersonHandsAndItems.java:92/97), GUI items seed 0 (GuiGraphicsExtractor.java:879 item(stack, x, y)).
static int32 GCompassSeed = 0;

// Camera.modifyFovBasedOnDeathOrFluid (Camera.java:239-253), shared with the HUD overlays (MCHud.cpp MCHud_ModifyFov) and the hand's hudFov.
double MCFov_ModifyDeathOrFluid(double Fov, bool bDead, bool bInFluid, float Partial, double EffectScale)
{
	if (bDead) // this.entity instanceof LivingEntity cameraEntity && isDeadOrDying (Camera.java:241-242); first person camera entity = the own player
	{
		const double Duration = FMath::Min((double)MCHud_DeathTime + (double)Partial, 20.0); // Math.min(deathTime + partialTicks, 20.0F) (:242)
		const double DeathZoom = (1.0 - 500.0 / (Duration + 500.0)) * 2.0 + 1.0; // deathZoom (:243)
		Fov /= FMath::Lerp(1.0, DeathZoom, EffectScale); // fov /= Mth.lerp(effectScale, 1.0F, deathZoom) (:244)
	}
	if (bInFluid) // getFogType() == FOG_LAVA || FOG_WATER (:247-250); isEyeInFluid ports as GMCPlayer.bEyeInWater/bEyeInLava
		Fov *= FMath::Lerp(1.0, 0.85714287, EffectScale); // fov *= Mth.lerp(effectScale, 1.0F, 0.85714287F) (:248-249)
	return Fov;
}

const FMCItemUse& FMCItemUse::Of(int32 Id)
{
	static const TArray<FMCItemUse> T = []
	{
		TArray<FMCItemUse> R; TArray<uint8> B;
		if (!FFileHelper::LoadFileToArray(B, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcitemuse.bin"))) || B.Num() < 8 || FMemory::Memcmp(B.GetData(), "MCH1", 4) != 0)
		{ UE_LOG(LogMCUnreal, Error, TEXT("HAND: cannot load mcitemuse.bin (run Tools/java/run_dump_item_use.sh)")); return R; }
		int32 O = 4; auto Rd = [&](auto& V) { check(O + (int32)sizeof(V) <= B.Num()); FMemory::Memcpy(&V, &B[O], sizeof(V)); O += sizeof(V); }; int32 N; Rd(N); R.SetNum(N);
		for (FMCItemUse& I : R)
		{
			Rd(I.Use); Rd(I.UseTicks); Rd(I.AttackSwing); Rd(I.AttackTicks); Rd(I.InteractSwing); Rd(I.InteractTicks); Rd(I.SwapScale); Rd(I.AttackSpeed); Rd(I.MinCharge); Rd(I.Flags);
			if (I.Flags & Kinetic) { Rd(I.ContactCooldown); Rd(I.Delay); for (int32& M : I.MaxTicks) Rd(M); Rd(I.ForwardMovement); }
		}
		return R;
	}();
	static const FMCItemUse Empty; return T.IsValidIndex(Id) ? T[Id] : Empty;
}

const FMCHudState::FSlot& MCHandItem(int32 Hand)
{
	static const FMCHudState::FSlot Empty; const FMCHudState::FSlot& S = GMCHudState.Inventory[Hand ? 45 : 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)];
	return S.Count > 0 && S.ItemId > 0 ? S : Empty;
}

static float MCChargeDuration(const FMCHudState::FItemExtra& E) { return (float)FMath::FloorToInt32(FMath::Max(0.0f, E.CrossbowTime) * 20.0f); } // CrossbowItem.java:243-246 getChargeDuration = Mth.floor(modifyCrossbowChargingTime * 20); time = max(0, 1.25 - 0.25 per quick_charge level) (EnchantmentHelper.java:412-416, Enchantments.java:963)

bool MCItemBundle_Draw(FMCGuiList& L, const FMCHudState::FSlot& S, double X, double Y) // BundleSelectedItemSpecialRenderer between the two open pictures (template_bundle_open_back.json, _front.json)
{
	const FString& N = MCItemModels::NameOf(S.ItemId); const int32 Sel = S.Ext.BundleSelected;
	if (!N.EndsWith(TEXT("bundle")) || !S.Ext.BundleItems.IsValidIndex(Sel) || S.Ext.BundleItems[Sel].ItemId <= 0) return false;
	L.Texture(N + TEXT("_open_back.png"), X, Y, 0, 0, 16, 16, 16, 16, -1); L.Item(S.Ext.BundleItems[Sel].ItemId, X, Y); L.Texture(N + TEXT("_open_front.png"), X, Y, 0, 0, 16, 16, 16, 16, -1); return true;
}
int32 MCItemViewId(const FMCHudState::FSlot& S, bool bUsing, int32 Used, int32 Hand) // assets/minecraft/items/*.json; the numbers are the order in which DumpItems lists the branches. Hand: 0 main, 1 off, -1 unknown (compare the stack against the holding hand)
{
	static TMap<int32, int32> Base; // item id -> first variant id
	const FString& N = MCItemModels::NameOf(S.ItemId);
	int32* B = Base.Find(S.ItemId); if (!B) B = &Base.Add(S.ItemId, MCItemModels::IdOf(N + TEXT("@0"))); if (*B < 0) return MCItemModels::ViewOf(S.ItemId, S.Ext.TrimMaterial, S.Ext.Dye, S.Ext.Pack); // trims, honey, light level, statue poses, dyed wolf armour
	int32 V = 0;
	if (N == TEXT("bow")) { const float P = Used * 0.05f; V = !bUsing ? 3 : P >= 0.9f ? 1 : P >= 0.65f ? 0 : 2; }
	else if (N == TEXT("crossbow")) { const float P = Used / MCChargeDuration(S.Ext); V = S.Ext.Charged == 1 ? 0 : S.Ext.Charged == 2 ? 1 : !bUsing ? 5 : P >= 1.0f ? 3 : P >= 0.58f ? 2 : 4; } // CrossbowPull.java: pull = useDuration / getChargeDuration (:243-246), Quick Charge shortens it
	else if (N == TEXT("brush")) { const float P = bUsing ? FMath::Max(0, 200 - Used) % 10 * 0.1f : 0.0f; V = P >= 0.75f ? 2 : P >= 0.5f ? 1 : P >= 0.25f ? 0 : 3; }
	else if (N == TEXT("trident")) return bUsing ? *B + 1 : S.ItemId; // the table entry of the item itself already chooses by display context
	else if (N == TEXT("spyglass")) return S.ItemId;
	else if (N == TEXT("shield") || N == TEXT("goat_horn")) V = bUsing ? 0 : 1;
	else if (N == TEXT("elytra")) V = S.MaxDamage > 0 && S.Damage >= S.MaxDamage - 1 ? 0 : 1;
	else if (N == TEXT("fishing_rod")) // FishingRodCast.java:20-22: cast picture only while the bobber is out (bFishing) AND this is the stack in the arm Java chooses
	{
		// FishingHookRenderer.java:66-68 getHoldingArm: main hand while the main-hand stack is a fishing rod, otherwise the opposite (off) hand.
		const int32 Arm = MCItemModels::NameOf(MCHandItem(0).ItemId) == TEXT("fishing_rod") ? 0 : 1;
		const FMCHudState::FSlot& Held = MCHandItem(Arm);
		V = GMCHand.bFishing && (Hand >= 0 ? Hand == Arm : S.ItemId == Held.ItemId && S.Count == Held.Count && S.Damage == Held.Damage && S.Ext == Held.Ext) ? 0 : 1;
	}
	else if (N == TEXT("compass") || N == TEXT("recovery_compass"))
	{
		// FirstPersonHandsAndItems.java:84-97: seed = player.getId() +
		// ItemDisplayContext.java:13) when the main arm is right, the off hand the opposite (:84-86). GUI items (Hand < 0) take seed 0 (GuiGraphicsExtractor.java:879).
		const UMCConnection* Conn = MCSound_Connection();
		GCompassSeed = Hand < 0 || !Conn ? 0 : Conn->JoinGamePlayerId + ((Hand == 0) == (GMCHud.MainArm != 0) ? 4 : 3);
		if (N == TEXT("compass")) V = (S.Ext.bLodestone ? 0 : 33) + FMath::Clamp(FMath::FloorToInt32(GMCHand.CompassTo(S.Ext.bLodestone ? FMCHand::FTarget{ S.Ext.bLodestoneTarget, S.Ext.LodestoneDim, S.Ext.Lodestone } : GMCHand.Spawn) * 32.0f + 0.5f), 0, 32);
		else V = FMath::Clamp(FMath::FloorToInt32(GMCHand.CompassTo(GMCHand.Recovery) * 32.0f + 0.5f), 0, 32);
	}
	else if (N == TEXT("clock")) V = (GMCHand.bDaytime ? 0 : 65) + FMath::Clamp(FMath::FloorToInt32(GMCHand.Clock() * 64.0f + 0.5f), 0, 64);
	return *B + V;
}

void FMCHand::StartUse(int32 Hand)
{
	const FMCHudState::FSlot& S = MCHandItem(Hand); if (S.ItemId <= 0 || bUsing) return;
	bUsing = true; UseHand = Hand; UseItemId = S.ItemId; UseRemaining = UseTotal = FMCItemUse::OfSlot(S).UseTicks;
}

void FMCHand::ConsumeSound() const
{
	const FMCItemUse U = FMCItemUse::OfSlot(MCHandItem(UseHand)); const bool bDrink = U.Use == FMCItemUse::Drink; const FString& N = MCItemModels::NameOf(UseItemId);
	if (!bDrink) MCParticleHooks::OwnItemParticles(UseItemId, UseRemaining > 0 ? 5 : 16); // Consumable.onConsume: 16
	MCSoundManager::OnServerSound(!bDrink ? TEXT("minecraft:entity.generic.eat") : N == TEXT("honey_bottle") ? TEXT("minecraft:item.honey_bottle.drink") : TEXT("minecraft:entity.generic.drink"), 7, GMCPlayer.Pos.X, GMCPlayer.Pos.Y, GMCPlayer.Pos.Z,
		bDrink ? 0.5f : FMath::RandBool() ? 0.5f : 1.0f, bDrink ? FMath::FRandRange(0.9f, 1.0f) : 1.0f + 0.2f * (FMath::FRand() - FMath::FRand()), FMath::Rand());
}

void FMCHand::CompleteUse()
{
	if (!bUsing) return;
	const uint8 U = FMCItemUse::OfSlot(MCHandItem(UseHand)).Use; if (U == FMCItemUse::Eat || U == FMCItemUse::Drink) ConsumeSound();
	if (U == FMCItemUse::Spyglass) MCSoundManager::PlayPlayer(TEXT("item.spyglass.stop_using")); // SpyglassItem.finishUsingItem (:37-41)
	if (U == FMCItemUse::Eat || U == FMCItemUse::Drink) MCAct_AfterUse(MCHandItem(UseHand)); // ItemStack.finishUsingItem :399-403
	if (FMCGameplayData::Get().Item(UseItemId).Flags & FMCItemInfo::Food) // FoodProperties.onConsume
	{
		MCSoundManager::PlayPlayer(U == FMCItemUse::Drink ? TEXT("item.honey_bottle.drink") : TEXT("entity.generic.eat"), 1.0f, 1.0f + 0.4f * (FMath::FRand() - FMath::FRand())); // honey is the only food that is drunk
		MCSoundManager::PlayPlayer(TEXT("entity.player.burp"), 0.5f, FMath::FRandRange(0.9f, 1.0f));
	}
	StopUse();
}

// Player.java:1798-1800 getCurrentItemAttackStrengthDelay = (float)(1.0 / getAttributeValue(ATTACK_SPEED) * 20.0); the synced attribute already
// holds the item modifiers, haste, mining fatigue and /attribute changes (server applies them, LivingEntity.java:2964-2969). The Java client does
// NOT re-apply the held item locally: detectEquipmentUpdates is server-only (LivingEntity.java:2755,2780), so after a held item change the client
// keeps the last synced value until the server's next attributes packet (ClientPacketListener.java:2202-2226) — same here, nothing invented.
float FMCHand::AttackStrength(float A) const { return FMath::Clamp((AttackTicker + A) / (float)(1.0 / GMCPlayer.AttrAttackSpeed * 20.0), 0.0f, 1.0f); } // getAttackStrengthScale (Player.java:1808-1810)

// ClientPacketListener.findTotem :1119-1128: the first hand (InteractionHand.values: MAIN_HAND, OFF_HAND) whose stack has
//
// (DataComponents.DEATH_PROTECTION), so the item name is the component check here; the stack itself is kept (ItemActivation.activate :29 item.copy()).
void FMCHand::ActivateTotem()
{
	static const FString TotemName = TEXT("totem_of_undying"); // Items.TOTEM_OF_UNDYING
	for (int32 Hand = 0; Hand < 2; ++Hand)
	{
		const FMCHudState::FSlot& Held = MCHandItem(Hand);
		if (Held.ItemId > 0 && MCItemModels::NameOf(Held.ItemId) == TotemName) { Totem.Item = Held; break; }
	}
	if (Totem.Item.ItemId <= 0) { FMCHudState::FSlot Fresh; Fresh.ItemId = MCItemModels::IdOf(TotemName); Totem.Item = Fresh; }
	Totem.Ticks = 40;                                  // ItemActivation.java:30 ticks = 40 (ANIMATION_LENGTH :8)
	Totem.OffX = FMath::FRand() * 2.0f - 1.0f;         // :31 random.nextFloat() * 2.0F - 1.0F
	Totem.OffY = FMath::FRand() * 2.0f - 1.0f;         // :32
}

// ItemActivation.tick :14-21: only while ticks > 0; at 0 the item goes null and the animation is over (isActive :35-37).
void FMCHand::TickTotem()
{
	if (Totem.Ticks > 0 && --Totem.Ticks == 0) Totem.Item = FMCHudState::FSlot(); // :16-19 ticks--, then item = null at 0
}

static float PosMod(float V) { const float M = FMath::Fmod(V, 1.0f); return M < 0.0f ? M + 1.0f : M; }
void FMCHand::FWobble::Step(float Target, float Factor) { Delta = (Delta + (PosMod(Target - Rot + 0.5f) - 0.5f) * 0.1f) * Factor; Rot = PosMod(Rot + Delta); }
float FMCHand::CompassTo(const FTarget& T) const
{
	// CompassAngleState.java:75-79 isValidCompassTargetPos: a target is valid when it is set, in the owner's dimension and the owner does NOT
	// stand on its centre (BlockPos.distToCenterSqr(owner.position()) < 1e-5 -> random spin like "no target", :44-46).
	const bool bValid = T.bSet && T.Dim == Dim && FVector(T.Pos.X + 0.5 - GMCPlayer.Pos.X, T.Pos.Y + 0.5 - GMCPlayer.Pos.Y, T.Pos.Z + 0.5 - GMCPlayer.Pos.Z).SizeSquared() >= 1.0E-5;
	if (!bValid) return PosMod(Wob[1].Rot + (float)(GCompassSeed * 1327217883) / 2.1474836E9f); // CompassAngleState.java:49-56: noTargetWobbler.rotation() + hash(seed)/2.1474836E9F, positiveModulo 1; hash(:91-93) = seed * 1327217883, int wrap
	const float AF = (float)(FMath::Atan2(T.Pos.Z + 0.5 - GMCPlayer.Pos.Z, T.Pos.X + 0.5 - GMCPlayer.Pos.X) / (2.0 * PI)); // :81-85 angleToTarget = atan2(dz, dx)/(2 pi) at the block centre
	// :62,68-69: frozen world -> the raw rotation without the wobbler: 0.5F - (ownerYRotation - 0.25F - angleToTarget)
	if (!GMC264TickRateManager.RunsNormally()) return PosMod(0.5f - (PosMod(GMCPlayer.YRot / 360.0f) - 0.25f - AF));
	return PosMod(AF + Wob[0].Rot); // :58-72: angleToTarget + wobbler.rotation(), positiveModulo 1
}

bool FMCHand::Swing(int32 Hand, int32 Type, int32 Ticks)
{
	const int32 Dig = FMath::Max(GMCPlayer.Haste, GMCPlayer.ConduitPower); // getModifiedSwingDuration
	if (Dig >= 0) Ticks -= 1 + Dig; else if (GMCPlayer.MiningFatigue >= 0) Ticks += (1 + GMCPlayer.MiningFatigue) * 2;
	if (SwingHand >= 0 && SwingTicks <= SwingDuration / 2 && SwingTicks > 0) return false;
	if (Hand != SwingHand || Type != SwingType || Ticks != SwingDuration) Anim = AnimO = 0.0f;
	SwingHand = Hand; SwingType = Type; SwingDuration = Ticks; SwingTicks = 0; ++SwingSerial; SwingHandLast = Hand; return true;
}

void FMCHand::Tick(float XRot, float YRot, bool bBusy)
{
	if (GMC264TickRateManager.RunsNormally()) TickTotem(); // GameRenderer.java:296,308 player.itemActivation().tick(), inside the runsNormally gate
	AnimO = Anim;
	if (SwingHand >= 0) { if (SwingDuration > 0) Anim = FMath::Min((float)SwingTicks / SwingDuration, 1.0f); if (SwingTicks++ > SwingDuration) { SwingHand = -1; Anim = 0.0f; } } else Anim = 0.0f;

	const FMCHudState::FSlot &NM = MCHandItem(0), &NO = MCHandItem(1); ++SwapTicker; ++AttackTicker;
	if (LastMainId != NM.ItemId) { ResetAttackStrength(); LastMainId = NM.ItemId; } // Player.tick
	MainHeightO = MainHeight; OffHeightO = OffHeight;
	// Only the server changes counts here, where the vanilla client predicts them: a smaller stack is the same stack.
	auto Same = [](const FMCHudState::FSlot& A, const FMCHudState::FSlot& B) { return A.ItemId == B.ItemId && A.CustomName == B.CustomName && A.Ext == B.Ext && B.Count <= A.Count; };
	auto Instant = [&](const FMCHudState::FSlot& Seen, const FMCHudState::FSlot& Next) { return Same(Seen, Next) || !(FMCItemUse::Of(Next.ItemId).Flags & FMCItemUse::SwapAnimation); };
	const bool bM = Instant(Main, NM), bO = Instant(Off, NO); if (bM) Main = NM; if (bO) Off = NO;
	if (bBusy) { MainHeight = FMath::Clamp(MainHeight - 0.4f, 0.0f, 1.0f); OffHeight = FMath::Clamp(OffHeight - 0.4f, 0.0f, 1.0f); }
	else
	{
		const float A = FMath::Clamp((SwapTicker + 1.0f) / (float)(1.0 / GMCPlayer.AttrAttackSpeed * 20.0), 0.0f, 1.0f); // getItemSwapScale(1), same delay as AttackStrength (Player.java:1812-1814)
		MainHeight += FMath::Clamp((bM ? A * A * A : 0.0f) - MainHeight, -0.4f, 0.4f); OffHeight += FMath::Clamp((bO ? 1.0f : 0.0f) - OffHeight, -0.4f, 0.4f);
	}
	if (MainHeight < 0.1f) Main = NM; if (OffHeight < 0.1f) Off = NO;

	bDaytime = FMCEnvironment::Get().LevelId() == TEXT("minecraft:overworld"); // ContextDimension: Level.dimension()
	// CompassAngleState.java:62-65 and :50-52: the two compass wobblers update only while the world runs —
	// shouldUpdate(gameTime) is false once the frozen gameTime stands still (RunsNormally() is the same
	// condition: gameTime only advances inside the ClientLevel.tick:306-311 gate). The two clock wobblers keep stepping.
	if (GMC264TickRateManager.RunsNormally())
	{
		Wob[0].Step(0.5f - (PosMod(YRot / 360.0f) - 0.25f), 0.8f); // :64 wobbler.update(gameTime, 0.5F - (ownerYRotation - 0.25F)), factor 0.8 (:35)
		Wob[1].Step(FMath::FRand(), 0.8f);                          // :51 noTargetWobbler.update(gameTime, random.nextFloat()), factor 0.8 (:36)
	}
	Wob[2].Step(FMCEnvironment::Get().Float(TEXT("sun_angle")) / 360.0f, 0.9f); Wob[3].Step(FMath::FRand(), 0.9f);

	if (!bBobSet || FMath::Abs(YRot - YBob) > 3600.0f) { XBob = XRot; YBob = YRot; bBobSet = true; }
	XBobO = XBob; YBobO = YBob; XBob += (XRot - XBob) * 0.5f; YBob += (YRot - YBob) * 0.5f;
}

namespace
{
	constexpr float HPI = 3.14159265f;
	float Sn(float A) { return mcm::Mth::sin(A); }
	float Cs(float A) { return mcm::Mth::cos(A); }

	void ArmPreSwing(FMCPose& P, float Inv, float A, float Sq, float I)
	{
		P.Translate(I * (-0.3f * Sn(Sq * HPI) + 0.64000005f), 0.4f * Sn(Sq * HPI * 2) - 0.6f + Inv * -0.6f, -0.4f * Sn(A * HPI) - 0.71999997f); P.Deg(YP, I * 45.0f);
	}
	void ItemArm(FMCPose& P, float I, float Inv) { P.Translate(I * 0.56f, -0.52f + Inv * -0.6f, -0.72f); }
	void SwingItem(FMCPose& P, float A, float I) // swingArmWithItem, applyItemArmAttackTransform
	{
		const float Sq = FMath::Sqrt(A); P.Translate(I * -0.4f * Sn(Sq * HPI), 0.2f * Sn(Sq * HPI * 2), -0.2f * Sn(A * HPI));
		const float Z = Sn(Sq * HPI); P.Deg(YP, I * (45.0f + Sn(A * A * HPI) * -20.0f)); P.Deg(ZP, I * Z * -20.0f); P.Deg(XP, Z * -80.0f); P.Deg(YP, I * -45.0f);
	}
	void Shake(FMCPose& P, float Held, float Power) { if (Power > 0.1f) P.Translate(0, Sn((Held - 0.1f) * 1.3f) * (Power - 0.1f) * 0.004f, 0); }
	const mcm::ModelPart* Arm(bool bSlim, bool bRight)
	{
		static std::unique_ptr<mcm::Model> M[2]; if (!M[bSlim]) { if (MCModels_Load()) M[bSlim] = mcm::MakeModel("PlayerModel", bSlim ? "player_slim#main" : "player#main"); if (!M[bSlim]) return nullptr; }
		mcm::ModelPart* R = M[bSlim]->root->Lookup(bRight ? "right_arm" : "left_arm"); if (!R) return nullptr;
		R->resetPose(); R->visible = true; R->zRot = bRight ? 0.1f : -0.1f; // AvatarRenderer.submitHand
		const UMCConnection* SleeveC = MCSound_Connection(); const FMCMetaValue* Parts = SleeveC ? SleeveC->Self.Metadata.Find(MCKey::Avatar::DATA_PLAYER_MODE_CUSTOMISATION) : nullptr;
		if (mcm::ModelPart* Sleeve = R->Find(bRight ? "right_sleeve" : "left_sleeve")) Sleeve->visible = Parts && (Parts->IntVal & (bRight ? 8 : 4)) != 0; // AvatarRenderer.java:249-250 hasSleeve = showRightSleeve / showLeftSleeve (FirstPersonHandsAndItemsRenderer.java:122-124), synched data 0 by default
		return R;
	}

	// Decoration name text (MapRenderer.java:66-77): white (-1), Font.DisplayMode.NORMAL, no background; glyphs on the
	// mcfont atlas with the BakedSheetGlyph geometry ported in MCNameTagMesh.cpp:86-101.
	void EmitMapName(const FMCMapDecoration& D, const FMCPose& Q, const FVector2D& Light, FMCItemMeshes& Out)
	{
		const FMCRichText Name = MCHud_Text(D.Name);
		int32 W = 0;
		// Font.width = sum of per-char advances, bold +1 (MCNameTagMesh.cpp:17-26; GlyphInfo.java:6-12); uncovered codepoints advance 6.
		for (const FMCTextRun& R : Name) for (const TCHAR Ch : R.Text) { const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph((uint16)Ch); W += (G ? (int32)G->Advance : 6) + (R.bBold ? 1 : 0); }
		const double S = FMath::Clamp(25.0 / (double)W, 0.0, 6.0 / 9.0); // :68-69 scale = Math.clamp(25.0F / width, 0.0F, 6.0F / 9.0F); width 0 -> clamp gives 6/9, no glyphs anyway
		FMCPose T = Q;
		T.Translate(D.X / 2.0 + 64.0 - W * S / 2.0, D.Y / 2.0 + 64.0 + 4.0, -0.025); // :71 centred left edge under the sprite
		T.Scale(S, S, -1.0); // :72
		T.Translate(0.0, 0.0, 0.1); // :73
		FMCModelMesh& Txt = Out.FindOrAdd(TEXT("mcfont")); // solid pass key, MCNameTagMesh.cpp:50
		const FVector N = T.Normal(0, 0, 1); // font +Z after the y-flip scale (MCNameTagMesh.cpp:51)
		double X = 0.0; // submitText(poseStack, 0.0F, 0.0F, ...) :75
		for (const FMCTextRun& R : Name) for (const TCHAR Ch : R.Text)
		{
			const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph((uint16)Ch);
			bool bDraw = G != nullptr; // uncovered codepoints draw nothing, the advance stays 6 (MCNameTagMesh.cpp:67)
			if (R.bObfuscated && Ch != TEXT(' ')) // Font.java:89-91: random glyph of the same ceil advance, space excluded (MCNameTagMesh.cpp:32-42)
			{
				const int32 Target = G ? (int32)G->Advance : 6;
				TArray<uint16> Cand;
				for (uint32 i = 0; i < MCGFont::GFontGlyphCount; ++i)
					if (MCGFont::GFontGlyphs[i].Advance == Target && MCGFont::GFontGlyphs[i].Kind != MCGFont::FONT_GLYPH_MISSING) Cand.Add(MCGFont::GFontGlyphs[i].Cp);
				if (Cand.Num()) { bDraw = true; G = MCGFont::GFontFindGlyph(Cand[FMath::RandHelper(Cand.Num())]); }
			}
			const double Adv = (G ? (double)G->Advance : 6.0) + (R.bBold ? 1.0 : 0.0); // GlyphInfo.getAdvance(bold) (MCNameTagMesh.cpp:69)
			if (bDraw && G && G->W != 0) // the space glyph has no pixels (MCNameTagMesh.cpp:88)
				for (int32 Pass = 0; Pass < (R.bBold ? 2 : 1); ++Pass) // bold draws a second copy at x + 1 (BakedSheetGlyph.render, MCNameTagMesh.cpp:94-100)
				{
					const double Ex = R.bBold ? 0.1 : 0.0, X0 = X + Pass, X1 = X0 + (double)G->W, Up = (double)G->Top, Dn = Up + (double)G->H;
					const double ShT = R.bItalic ? 1.0 - 0.25 * Up : 0.0, ShB = R.bItalic ? 1.0 - 0.25 * Dn : 0.0; // italic shears the top/bottom edges (MCNameTagMesh.cpp:93)
					const FVector Pos[4] = { T.Point(X0 + ShT - Ex, Up - Ex, 0), T.Point(X0 + ShB - Ex, Dn + Ex, 0), T.Point(X1 + ShB + Ex, Dn + Ex, 0), T.Point(X1 + ShT + Ex, Up - Ex, 0) };
					const FVector2D UV[4] = { { G->U0, G->V0 }, { G->U0, G->V1 }, { G->U1, G->V1 }, { G->U1, G->V0 } };
					MCVis_Quad(Txt, Pos, UV, N, FColor::White, Light, false);
				}
			X += Adv;
		}
	}

	// submitMap (FirstPersonHandsAndItemsRenderer.java:251-275): turn the pose to map-pixel space, draw the background quad,
	// then the map content. hasMapData (:263) = the stack has MAP_ID and its map data is synced (FirstPersonHandsAndItems.java:115-124).
	void SubmitMap(FMCPose& P, const FVector2D& Light, const FMCHudState::FSlot& It, FMCItemMeshes& Out)
	{
		P.Deg(YP, 180.0); P.Deg(ZP, 180.0); // :258-259 rotateDegrees(YP, 180) then rotateDegrees(ZP, 180)
		P.Scale(0.38, 0.38, 0.38); P.Translate(-0.5, -0.5, 0.0); P.Scale(0.0078125, 0.0078125, 0.0078125); // :260-262, 1/128 per map pixel
		const FMCMap* Map = It.Ext.MapId >= 0 ? MCMap_Find(It.Ext.MapId) : nullptr;
		const FVector Pos[4] = { P.Point(-7.0, 135.0, 0.0), P.Point(135.0, 135.0, 0.0), P.Point(135.0, -7.0, 0.0), P.Point(-7.0, -7.0, 0.0) }; // :267-270
		const FVector2D UV[4] = { { 0.0, 1.0 }, { 1.0, 1.0 }, { 1.0, 0.0 }, { 0.0, 0.0 } };
		MCVis_Quad(Out.FindOrAdd(Map ? TEXT("map/map_background_checkerboard") : TEXT("map/map_background")), Pos, UV, P.Normal(0, 0, 1), FColor::White, Light, false); // :265-271 with the textures of :30-31
		if (Map) MCMap_Content(*Map, P, Light, false, Out); // :272-273; a held map shows every decoration (showOnlyFrame = false)
	}
}

// MapRenderer.submit content at pose P (MapRenderer.java:39-82): the pixel quads, then the decorations with their name text.
void MCMap_Content(const FMCMap& Map, const FMCPose& P, const FVector2D& Light, bool bShowOnlyFrame, FMCItemMeshes& Out)
{
	// Map picture (MapRenderer.java:40-43): 128x128 at z = MAP_Z_OFFSET = -0.01, uv 0..1, as MapTextureManager's dynamic texture; uploaded again only when a packet changed it.
	static TMap<int32, int32> Uploaded; const FString Key = FString::Printf(TEXT("map/dynamic_%d"), Map.Id);
	if (int32* Rev = Uploaded.Find(Map.Id); !Rev || *Rev != Map.Revision) { TArray<FColor> Px; MCMap_Pixels(Map, Px); MCWorldTexture_Set(Key, 128, 128, Px); Uploaded.Add(Map.Id, Map.Revision); }
	{
		const FVector Pos[4] = { P.Point(0, 128, -0.01), P.Point(128, 128, -0.01), P.Point(128, 0, -0.01), P.Point(0, 0, -0.01) };
		const FVector2D UV[4] = { { 0.0, 1.0 }, { 1.0, 1.0 }, { 1.0, 0.0 }, { 0.0, 0.0 } };
		MCVis_Quad(Out.FindOrAdd(Key), Pos, UV, P.Normal(0, 0, -1), FColor::White, Light, false);
	}
	// Decorations (MapRenderer.java:47-81); the showOnlyFrame gate keeps only the renderOnFrame types when set (:48).
	int32 Count = 0;
	for (const FMCMapDecoration& D : Map.Decorations)
	{
		if (bShowOnlyFrame && !D.bRenderOnFrame) continue; // :48 if (!showOnlyFrame || decoration.renderOnFrame)
		FMCPose Q = P;
		Q.Translate(D.X / 2.0 + 64.0, D.Y / 2.0 + 64.0, -0.02); // :50 map pixels = x / 2 + 64
		Q.Deg(ZP, D.Rot * 360.0 / 16.0); // :51 rotation degrees = rot * 360 / 16 (rot masked &15, MapDecoration.java:28)
		Q.Scale(4.0, 4.0, 3.0); // :52
		Q.Translate(-0.125, 0.125, 0.0); // :53
		const double Z = Count * -0.001; // :56 DECORATION_Z_OFFSET stacking per decoration
		const FVector Pos[4] = { Q.Point(-1.0, 1.0, Z), Q.Point(1.0, 1.0, Z), Q.Point(1.0, -1.0, Z), Q.Point(-1.0, -1.0, Z) }; // :58-61 sprite quad
		const FVector2D UV[4] = { { 0.0, 0.0 }, { 1.0, 0.0 }, { 1.0, 1.0 }, { 0.0, 1.0 } }; // full sprite rect; the port ships one png per decoration under map/decorations/
		MCVis_Quad(Out.FindOrAdd(FString::Printf(TEXT("map/decorations/%s"), *D.Sprite)), Pos, UV, Q.Normal(0, 0, 1), FColor::White, Light, false);
		if (D.bHasName) EmitMapName(D, Q, Light, Out); // :66-77 name text under the sprite
		++Count; // :79
	}
}

void FMCHand::Draw(UProceduralMeshComponent* Mesh, float Pt, float XRot, float YRot, const FVector& Cam, const FRotator& Rot, float Fov, float HudFov, const FVector2D& Light, bool bBob)
{
	FMCItemMeshes Out; FMCPose Root;
	// GameRenderer.renderItemInHand: positions are eye-relative in world axes, so that the entity lighting is too.
	const double Yr = FMath::DegreesToRadians((double)YRot), Xr = FMath::DegreesToRadians((double)XRot);
	const FVector Fwd(-FMath::Sin(Yr) * FMath::Cos(Xr), -FMath::Sin(Xr), FMath::Cos(Yr) * FMath::Cos(Xr)), Right(-FMath::Cos(Yr), 0, -FMath::Sin(Yr)), Up = FVector::CrossProduct(Right, Fwd);
	for (int32 r = 0; r < 3; ++r) { Root.M[r][0] = Right[r]; Root.M[r][1] = Up[r]; Root.M[r][2] = -Fwd[r]; }
	{ const FMCPose Base = Root; for (int32 r = 0; r < 3; ++r) for (int32 c = 0; c < 3; ++c) Root.M[r][c] = Base.M[r][0] * HurtPose.M[0][c] + Base.M[r][1] * HurtPose.M[1][c] + Base.M[r][2] * HurtPose.M[2][c]; } // GameRenderer.java:385: bobHurt before bobView
	if (bBob) { float X, Y, R, Pi; GMCPlayer.ViewBob(Pt, X, Y, R, Pi); Root.Translate(X, Y, 0); Root.Deg(ZP, R); Root.Deg(XP, Pi); }
	const float Attack = SwingAmount(Pt); const int32 AttackHand = SwingHand < 0 ? 0 : SwingHand;
	Root.Deg(XP, (XRot - FMath::Lerp(XBobO, XBob, Pt)) * 0.1f); Root.Deg(YP, (YRot - FMath::Lerp(YBobO, YBob, Pt)) * 0.1f);

	static const int32 BowId = MCItemModels::IdOf(TEXT("bow")), CrossId = MCItemModels::IdOf(TEXT("crossbow")), SpyId = MCItemModels::IdOf(TEXT("spyglass"));
	const FMCHudState::FSlot &RealMain = MCHandItem(0), &RealOff = MCHandItem(1); bool bShow[2] = { true, true }; // evaluateWhichHandsToRender
	auto Charged = [](const FMCHudState::FSlot& S) { return S.ItemId == CrossId && S.Ext.Charged != 0; };
	if (RealMain.ItemId == BowId || RealOff.ItemId == BowId || RealMain.ItemId == CrossId || RealOff.ItemId == CrossId)
	{
		if (!bUsing) bShow[1] = !Charged(RealMain);
		else { const int32 U = MCHandItem(UseHand).ItemId; if (U != BowId && U != CrossId) bShow[1] = !(UseHand == 0 && Charged(RealOff)); else bShow[1 - UseHand] = false; }
	}
	const bool bScoping = bUsing && MCHandItem(UseHand).ItemId == SpyId;

	for (int32 H = 0; H < 2; ++H)
	{
		if (!bShow[H] || bScoping) continue;
		const FMCHudState::FSlot& It = H ? Off : Main; const FMCItemUse U = FMCItemUse::OfSlot(It); const bool bRight = (H == 0) == (GMCHud.MainArm != 0); const float I = bRight ? 1.0f : -1.0f; // arm = hand == MAIN_HAND ? mainArm : mainArm.getOpposite()
		const float Inv = (It.ItemId > 0 ? U.SwapScale : 1.0f) * (1.0f - (H ? FMath::Lerp(OffHeightO, OffHeight, Pt) : FMath::Lerp(MainHeightO, MainHeight, Pt))), A = AttackHand == H ? Attack : 0.0f; const bool bSwing = SwingHand == H;
		FMCPose P = Root;
		if (It.ItemId <= 0)
		{
			if (H || bInvisible) continue;
			if (bSwing && SwingType == 1) { const float Sq = FMath::Sqrt(A); ArmPreSwing(P, Inv, A, Sq, I); P.Deg(YP, I * Sn(Sq * HPI) * 70.0f); P.Deg(ZP, I * Sn(A * A * HPI) * -20.0f); } else ArmPreSwing(P, Inv, 0, 0, I);
			P.Translate(-I, 3.6f, 3.5f); P.Deg(ZP, I * 120.0f); P.Deg(XP, 200.0f); P.Deg(YP, I * -135.0f); P.Translate(I * 5.6f, 0, 0);
			if (const mcm::ModelPart* R = Arm(bSlim, bRight)) MCModel_Emit(*R, P, FColor::White, 255, 0, Out.FindOrAdd(Skin));
			continue;
		}
		if (It.Ext.MapId >= 0) // :470
		{
			if (!H && Off.ItemId <= 0) // :471 isMainHand && state.offHandItem.isEmpty() -> two-handed map; offHandItem is the shown stack (FirstPersonHandsAndItems.java:79), which follows the inventory only after the swap
			{
				const float Sq = FMath::Sqrt(A); bool bSwung = false; // submitTwoHandedMap :190-243; currentSwing has NO hand check (:201), attack is this hand's value (:408/:426)
				if (SwingHand >= 0)
				{
					if (SwingType == 1) { const float YSwing = -0.2f * Sn(A * HPI); P.Translate(0.0f, -YSwing / 2.0f, -0.4f * Sn(Sq * HPI)); bSwung = true; } // WHACK :207-212
					else if (SwingType == 2) { MCSpearAnim::FirstPersonAttack(A, P, 1, 0.0, false); bSwung = true; } // STAB :213-216
				}
				const float Tilt = -Cs(FMath::Clamp(1.0f - XRot / 45.0f + 0.1f, 0.0f, 1.0f) * HPI) * 0.5f + 0.5f; // calculateMapTilt :108-112 with xRot = the player pitch (:404)
				P.Translate(0.0f, 0.04f + Inv * -1.2f + Tilt * -0.5f, -0.72f); P.Deg(XP, Tilt * -85.0f); // applyTwoHandedMapTilt :224, :245-249
				if (!bInvisible) // :226-233 avatarRenderState.isInvisible
				{
					const FMCPose Save = P; P.Deg(YP, 90.0f); // :228-229 pushPose + rotateDegrees(YP, 90)
					for (int32 A2 = 0; A2 < 2; ++A2) // submitMapHand RIGHT then LEFT (:230-231)
					{
						const float I2 = A2 ? -1.0f : 1.0f; // :133 invert = arm == HumanoidArm.RIGHT
						FMCPose H2 = P; H2.Deg(YP, 92.0f); H2.Deg(XP, 45.0f); H2.Deg(ZP, I2 * -41.0f); H2.Translate(I2 * 0.3f, -1.1f, 0.45f); // :134-137
						if (const mcm::ModelPart* R = Arm(bSlim, A2 == 0)) MCModel_Emit(*R, H2, FColor::White, 255, 0, Out.FindOrAdd(Skin)); // :138 submitPlayerHand
					}
					P = Save; // :232 popPose
				}
				if (bSwung) P.Deg(XP, Sn(Sq * HPI) * 20.0f); // :235-238 hasSwung
				P.Scale(2.0f, 2.0f, 2.0f); // :240
				SubmitMap(P, Light, It, Out); // :241 submitMap with mainHand = true
			}
			else // submitOneHandedMap :142-188
			{
				P.Translate(I * 0.125f, -0.125f, 0.0f); // :154 translate(invert * 0.125, -0.125, 0)
				if (!bInvisible) // :156-162 avatarRenderState.isInvisible
				{
					const FMCPose Save = P; P.Deg(ZP, I * 10.0f); // :158-159 pushPose + rotateDegrees(ZP, invert * 10)
					if (bSwing) // submitPlayerArm :289-294 applies the swing only when currentSwing.hand() == hand
					{
						if (SwingType == 1) { const float Sq = FMath::Sqrt(A); ArmPreSwing(P, Inv, A, Sq, I); P.Deg(YP, I * Sn(Sq * HPI) * 70.0f); P.Deg(ZP, I * Sn(A * A * HPI) * -20.0f); } // applyArmSwing WHACK :308-315
						else if (SwingType == 2) { ArmPreSwing(P, Inv, 0.0f, 0.0f, I); MCSpearAnim::FirstPersonAttack(A, P, (int32)I); } // STAB :316-319
					}
					else ArmPreSwing(P, Inv, 0.0f, 0.0f, I); // :292-293 positionArmPreSwing(0, 0)
					P.Translate(-I, 3.6f, 3.5f); P.Deg(ZP, I * 120.0f); P.Deg(XP, 200.0f); P.Deg(YP, I * -135.0f); P.Translate(I * 5.6f, 0.0f, 0.0f); // :296-300
					if (const mcm::ModelPart* R = Arm(bSlim, bRight)) MCModel_Emit(*R, P, FColor::White, 255, 0, Out.FindOrAdd(Skin)); // :301 submitPlayerHand
					P = Save; // :161 popPose
				}
				P.Translate(I * 0.51f, -0.08f + Inv * -1.2f, -0.75f); // :164-165 pushPose + translate
				if (bSwing) // :166-167 currentSwing.hand() == hand
				{
					if (SwingType == 1)
					{
						const float Sq = FMath::Sqrt(A), XSwing = Sn(Sq * HPI); // :170-171
						P.Translate(I * (-0.5f * XSwing), 0.4f * Sn(Sq * HPI * 2) - 0.3f * XSwing, -0.3f * Sn(A * HPI)); // :172-175
						P.Deg(XP, XSwing * -45.0f); P.Deg(YP, I * XSwing * -30.0f); // :176-177
					}
					else if (SwingType == 2) MCSpearAnim::FirstPersonAttack(A, P, (int32)I, -0.3, true); // :180 STAB
				}
				SubmitMap(P, Light, It, Out); // :185 submitMap; arm == mainArm picks this hand's map data (:263-264), which is It here
			}
			continue;
		}
		const bool bUse = bUsing && UseRemaining > 0 && UseHand == H; const float Left = UseRemaining - Pt + 1.0f, Held = U.UseTicks - Left;
		if (It.ItemId == CrossId)
		{
			ItemArm(P, I, Inv);
			if (bUse && !It.Ext.Charged)
			{
				P.Translate(I * -0.4785682f, -0.094387f, 0.05731531f); P.Deg(XP, -11.935f); P.Deg(YP, I * 65.3f); P.Deg(ZP, I * -9.785f);
				const float Pw = FMath::Min(1.0f, Held / MCChargeDuration(It.Ext)); Shake(P, Held, Pw); P.Translate(0, 0, Pw * 0.04f); P.Scale(1, 1, 1 + Pw * 0.2f); P.Deg(YP, I * -45.0f); // FirstPersonHandsAndItemsRenderer.java:486-501: power = timeHeld / chargeDuration (:99-102 render state = CrossbowItem.getChargeDuration)
			}
			else { if (bSwing && SwingType == 1) SwingItem(P, A, I); if (It.Ext.Charged && A < 0.001f && !H) { P.Translate(I * -0.641864f, 0, 0); P.Deg(YP, I * 10.0f); } }
		}
		else if (bUse)
		{
			if (U.Use != FMCItemUse::Eat && U.Use != FMCItemUse::Drink && U.Use != FMCItemUse::Spear) ItemArm(P, I, Inv);
			switch (U.Use)
			{
			case FMCItemUse::Eat: case FMCItemUse::Drink:
			{
				const float S = Left / U.UseTicks; if (S < 0.8f) P.Translate(0, FMath::Abs(Cs(Left / 4.0f * HPI) * 0.1f), 0);
				const float J = 1.0f - (float)FMath::Pow((double)S, 27.0); P.Translate(J * 0.6f * I, J * -0.5f, 0); P.Deg(YP, I * J * 90.0f); P.Deg(XP, J * 10.0f); P.Deg(ZP, I * J * 30.0f); ItemArm(P, I, Inv); break;
			}
			case FMCItemUse::Block: if (!(U.Flags & FMCItemUse::Shield)) { P.Translate(I * -0.14142136f, 0.08f, 0.14142136f); P.Deg(XP, -102.25f); P.Deg(YP, I * 13.365f); P.Deg(ZP, I * 78.05f); } break;
			case FMCItemUse::Bow:
			{
				P.Translate(I * -0.2785682f, 0.18344387f, 0.15731531f); P.Deg(XP, -13.935f); P.Deg(YP, I * 35.3f); P.Deg(ZP, I * -9.785f);
				float Pw = Held / 20.0f; Pw = FMath::Min(1.0f, (Pw * Pw + Pw * 2.0f) / 3.0f); Shake(P, Held, Pw); P.Translate(0, 0, Pw * 0.04f); P.Scale(1, 1, 1 + Pw * 0.2f); P.Deg(YP, I * -45.0f); break;
			}
			case FMCItemUse::Trident:
			{
				P.Translate(I * -0.5f, 0.7f, 0.1f); P.Deg(XP, -55.0f); P.Deg(YP, I * 35.3f); P.Deg(ZP, I * -9.785f);
				const float Pw = FMath::Min(1.0f, Held / 10.0f); Shake(P, Held, Pw); P.Translate(0, 0, Pw * 0.2f); P.Scale(1, 1, 1 + Pw * 0.2f); P.Deg(YP, I * -45.0f); break;
			}
			case FMCItemUse::Brush:
			{
				const float Sw = -15.0f + 75.0f * Cs((1.0f - (float)(UseRemaining % 10 - Pt + 1.0f) / 10.0f) * 2.0f * HPI);
				if (!bRight) { P.Translate(0.1, 0.83, 0.35); P.Deg(XP, -80.0f); P.Deg(YP, -90.0f); P.Deg(XP, Sw); P.Translate(-0.3, 0.22, 0.35); } else { P.Translate(-0.25, 0.22, 0.35); P.Deg(XP, -80.0f); P.Deg(YP, 90.0f); P.Deg(XP, Sw); } break;
			}
			case FMCItemUse::Bundle: SwingItem(P, A, I); break;
			case FMCItemUse::Spear: P.Translate(I * 0.56f, -0.52f, -0.72f); MCSpearAnim::FirstPersonUse(MCKineticHit_Ticks(GMCHand_OwnEid(), Pt), P, Held, bRight ? 1 : 0, MCSpear_Of(MCItemModels::NameOf(It.ItemId))); break;
			default: break;
			}
		}
		else if (bAutoSpin) { ItemArm(P, I, Inv); P.Translate(I * -0.4f, 0.8f, 0.3f); P.Deg(YP, I * 65.0f); P.Deg(ZP, I * -85.0f); }
		else { ItemArm(P, I, Inv); if (bSwing) { if (SwingType == 1) SwingItem(P, A, I); else if (SwingType == 2) MCSpearAnim::FirstPersonAttack(A, P, (int32)I); } }
		const FMCItemTints T = MCPackItem_With(MCItemModels::TintsOf(It.Ext.Dye, It.Ext.bHasPotion, It.Ext.PotionColor, It.Ext.FireworkExplosion, It.Ext.bFoil, It.Ext.BannerPatterns, It.Ext.BaseColor), It, bUse); // Dye.java:19, Potion.java:25-26, Firework.java:26-48 stack-component tints; Q337 banner layers + base colour from the held stack
		MCItemModels::Emit(MCItemViewId(It, bUse, UsedTicks(), H), bRight ? EMCItemContext::FirstPersonRight : EMCItemContext::FirstPersonLeft, P, Light, Out, FVector::ZeroVector, 255, &T);
	}

	// ScreenEffectRenderer.renderItemActivationAnimation :70-96, submitted right after the hand into the same hud projection
	// (GameRenderer.java:670-686, hudFov), pure camera space: no view bobbing and no hand input lag, its pose starts from the identity (:85-91).
	if (Totem.Item.ItemId > 0 && Totem.Ticks > 0) // LevelExtractor.java:424 player.itemActivation().isActive()
	{
		static FMCCameraFx TFx; float TAspect = 16.0f / 9.0f; // ScreenEffectRenderer.java:82 aspect = window width/height; fallback as MCFishingLine.cpp:72
		if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport) { const FVector2D TSize = GEngine->GameViewport->Viewport->GetSizeXY(); if (TSize.Y > 0.0) TAspect = (float)(TSize.X / TSize.Y); }
		TFx.AspectRatio = TAspect; // :81-82 windowRenderState.width / height
		FMCPose TQ = TFx.ScreenEffectPose(Pt, (float)Totem.Ticks, Totem.OffX, Totem.OffY); // :73-91, ticks = ItemActivation.ticks
		FMCPose TPose; // TPose = camera basis (as Root at :283-284, without the bob) * TQ
		for (int32 r = 0; r < 3; ++r) for (int32 c = 0; c < 4; ++c)
		{
			double TS = 0.0;
			for (int32 k = 0; k < 3; ++k) { const double BK = k == 0 ? Right[r] : k == 1 ? Up[r] : -Fwd[r]; TS += BK * TQ.M[k][c]; }
			TPose.M[r][c] = TS;
		}
		const FMCItemTints TTint = MCPackItem_With(MCItemModels::TintsOf(Totem.Item.Ext.Dye, Totem.Item.Ext.bHasPotion, Totem.Item.Ext.PotionColor, Totem.Item.Ext.FireworkExplosion, Totem.Item.Ext.bFoil, Totem.Item.Ext.BannerPatterns, Totem.Item.Ext.BaseColor), Totem.Item, false); // the copied stack's tints as :415
		MCItemModels::Emit(MCItemViewId(Totem.Item, false, 0, -1), EMCItemContext::Fixed, TPose, FVector2D(240, 240), Out, FVector::ZeroVector, 255, &TTint); // LevelExtractor.java:429 ItemDisplayContext.FIXED; :93 packed light 15728880 = LightTexture.pack(15, 15) fullbright = 240/240 here
	}

	// The hand has its own field of view and an empty depth buffer in vanilla. Here: stretch across the screen by the ratio of the two views and shrink towards the eye so that no block can be in front.
	const double K = FMath::Tan(FMath::DegreesToRadians(Fov * 0.5)) / FMath::Tan(FMath::DegreesToRadians(HudFov * 0.5)), S = 0.2;
	const FRotationMatrix RM(Rot); const FVector CF = RM.GetScaledAxis(EAxis::X), CR = RM.GetScaledAxis(EAxis::Y), CU = RM.GetScaledAxis(EAxis::Z);
	for (auto& KV : Out)
	{
		FMCModelMesh& M = KV.Value; if (M.L.Num() != M.P.Num()) M.L.Init(Light, M.P.Num());
		for (FVector& V : M.P) { const FVector W(V.X, V.Z, V.Y); FVector Vs((W | Right) * K, (W | Up) * K, (W | Fwd)); if (GMCSpinWarp.bActive) Vs = GMCSpinWarp.InvWarp.TransformVector(Vs); V = (CR * Vs.X + CU * Vs.Y + CF * Vs.Z) * S; } // UE view space x right y up z forward; the hand keeps its own unwarped hud projection (GameRenderer.java:670-674): undo the view-space warp
	}
	if (Mesh->CastShadow) Mesh->SetCastShadow(false); // nothing casts one but in the realistic look, and there the hand must not darken the world
	Mesh->SetWorldLocationAndRotation(Cam, FQuat::Identity); const bool bCard = MCLook_On() && MCGpuModels::On(); if (bCard) MCGpuModels::Who(1ull << 40, 2); Sections = MCItemModels::Upload(Mesh, Out, Sections, 0, bCard ? &Cam : nullptr); if (bCard) MCGpuModels::Who(0); // the realistic look: with the mobs, where the engine learns how it moves
}
