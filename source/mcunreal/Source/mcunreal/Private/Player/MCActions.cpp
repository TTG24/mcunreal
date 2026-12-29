#include "Player/MCActions.h"
#include "Net/MCRegistryData.h"
#include "Net/MCItemHash.h" // MCItemHash_Component
#include "World/MCPackItems.h" // FMCPackComps
#include "Player/MCEntityPlace.h"
#include "Player/MCMobTouch.h"
#include "Player/MCBlockTouch.h"
#include "Gui/MCMenuRules.h" // MCMenu_PatchValue
#include "Entity/MCSkins.h"
#include "Engine/Engine.h" // Q217b: GEngine for the mc.test.pick console command
#include "Gui/MCHud.h"
#include "Player/MCHand.h"
#include "World/MCBlockFx.h"
#include "World/MCParticles.h"
#include "World/MCAmbientParticles.h"
#include "World/MCItemModels.h"
#include "Player/MCPlaceState.h"
#include "World/MCBlockRegistry.h"
#include "World/MCSpecialBlocks.h" // MCSpecial::Data — test block/instance BE data (World/MCSpecialBlocks.h:24)
#include "Components/PrimitiveComponent.h"
#include "ProceduralMeshComponent.h"
#include "World/MCEnvironment.h"
#include "Player/MCPhysics.h"
#include "Player/MCOptions.h" // GMCOptions.Get(TEXT("toggleAttack"/"toggleUse"))
#include "Player/MCToolUse.h"
#include "Player/MCBlockRules.h"
#include "Player/MCUnrealPlayerController.h"
#include "MCUnreal.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEntityPick.h"
#include "Entity/MCBabyDims.h" // MCEntity_Box, MCEntity_IsPickable, MCEntity_PickRadius, MCEntity_WorldBox
#include "Entity/MCEntityTypeIds.generated.h"
#include "Gui/MCDeathScreen.h"
#include "Gui/MCHudState.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCItemValues.h" // Q297: FMCItemValues — the used item's enchantments for riptide strength (TridentItem.java:69)
#include "Gui/MCItemProps.h" // Q496: MCItem_MaxStack for the swapped armour piece joining the inventory (Inventory.java :277-292)
#include "World/MCParticleHooks.h" // Q496: MCParticleHooks::OwnItemParticles for the instant consume (Consumable.java :106-108)
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "Generated/MCItemIcons.generated.h" // Q322: MC_COMP_* kind ids for the Q322 component-patch scan below
#include "Net/MCTagStore.h" // Q322: GMCTags — adventure-mode "blocks" tag matching (MCTagStore.h:15)
#include "Render/MCChunkActor.h"
#include "Render/MCWeather.h" // Q297: AMCWeatherActor::RainsAt — Entity.isInRain (Entity.java:1641-1644)
#include "Player/MCOwnRide.h"
#include "Sound/MCSoundManager.h"
#include "World/MCWorldManager.h"

// Q500: the ToggleKeyMapping sticky states (ToggleKeyMapping.java:34-42) of all four toggles (Options.java:661-670),
// shared with MCUnrealPlayerController.cpp: the screen edge in Tick writes them (Gui.java:310-318) and the movement
// tick below reads the sneak/sprint pair. key.attack/key.use live here (TickMcActions), key.sneak/key.sprint in the controller.
bool GMCTgAttackDown = false, GMCTgAttackReleasedByScreen = false, GMCTgUseDown = false, GMCTgUseReleasedByScreen = false;
extern bool GMCTgSneakDown, GMCTgSneakReleasedByScreen, GMCTgSprintDown, GMCTgSprintReleasedByScreen; // MCUnrealPlayerController.cpp, above Tick

// Gui.java:310-312 opening a screen -> KeyMapping.releaseAll (KeyMapping.java:59-63) -> ToggleKeyMapping.release
// (:44-51): a sticky down in toggle mode records releasedByScreenWhenDown (:46-48), then reset() (:62-64) turns it off.
void MCMCReleaseAllToggleKeys()
{
	if (GMCOptions.Get(TEXT("toggleAttack")) != 0.0 && GMCTgAttackDown) GMCTgAttackReleasedByScreen = true; // needsToggle && isDown, ToggleKeyMapping.java:46
	GMCTgAttackDown = false;
	if (GMCOptions.Get(TEXT("toggleUse")) != 0.0 && GMCTgUseDown) GMCTgUseReleasedByScreen = true;
	GMCTgUseDown = false;
	if (GMCOptions.Get(TEXT("toggleCrouch")) != 0.0 && GMCTgSneakDown) GMCTgSneakReleasedByScreen = true; // Options.java:661 key.sneak
	GMCTgSneakDown = false;
	if (GMCOptions.Get(TEXT("toggleSprint")) != 0.0 && GMCTgSprintDown) GMCTgSprintReleasedByScreen = true; // Options.java:662 key.sprint
	GMCTgSprintDown = false;
}

// LocalPlayer.java:353-356 respawn(): KeyMapping.resetToggleKeys (KeyMapping.java:73-79) -> reset() (:62-64):
// every toggle's sticky state off; releasedByScreenWhenDown is not touched.
void MCMCResetToggleKeys()
{
	GMCTgAttackDown = false; GMCTgUseDown = false; GMCTgSneakDown = false; GMCTgSprintDown = false;
}

const FMCGameplayData& FMCGameplayData::Get()
{
	static FMCGameplayData D = [] { FMCGameplayData N; N.Load(); return N; }();
	return D;
}

void FMCGameplayData::Load()
{
	const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcgameplay.bin");
	TArray<uint8> B;
	if (!FFileHelper::LoadFileToArray(B, *Path) || B.Num() < 16 || FMemory::Memcmp(B.GetData(), "MCG1", 4) != 0)
	{
		UE_LOG(LogMCUnreal, Error, TEXT("ACTIONS: cannot load %s (run Tools/java/run_dump_gameplay.sh)"), *Path);
		return;
	}
	int32 O = 4; bool bOk = true;
	auto Read = [&](auto& V) { if (O + (int32)sizeof(V) > B.Num()) { bOk = false; return; } FMemory::Memcpy(&V, B.GetData() + O, sizeof(V)); O += sizeof(V); };
	int32 NumStates = 0, NumBlocks = 0, NumItems = 0, NumEntities = 0;
	Read(NumStates);
	TArray<float> H; H.SetNumZeroed(NumStates); BlockId.SetNumZeroed(NumStates); StateFlags.SetNumZeroed(NumStates);
	for (int32 i = 0; i < NumStates && bOk; ++i) { Read(H[i]); Read(BlockId[i]); Read(StateFlags[i]); }
	Read(NumBlocks); Read(NumItems);
	Items.SetNum(NumItems);
	for (FMCItemInfo& I : Items)
	{
		Read(I.Flags); Read(I.UseTicks);
		if (!(I.Flags & FMCItemInfo::HasTool)) continue;
		Read(I.DefaultSpeed);
		I.Speed.SetNumZeroed(NumBlocks); I.Correct.SetNumZeroed(NumBlocks);
		for (int32 k = 0; k < NumBlocks && bOk; ++k) { Read(I.Speed[k]); Read(I.Correct[k]); }
	}
	Read(NumEntities); EntityDims.SetNumZeroed(NumEntities);
	for (FVector3f& E : EntityDims) { Read(E.X); Read(E.Y); Read(E.Z); }
	if (!bOk) { UE_LOG(LogMCUnreal, Error, TEXT("ACTIONS: %s is truncated"), *Path); return; }
	Hardness = MoveTemp(H);
	UE_LOG(LogMCUnreal, Log, TEXT("ACTIONS: %d states, %d items, %d entity types"), NumStates, NumItems, NumEntities);
}

FVector2f FMCGameplayData::EntitySize(const FString& TypeName) const
{
	static const TMap<FString, int32> Index = []
	{
		TMap<FString, int32> M;
		for (uint32 i = 0; i < MCEntityTypes::GEntityTypeIdCount; ++i) M.Add(FString(MCEntityTypes::GEntityTypeIds[i]), (int32)i);
		return M;
	}();
	const int32* I = Index.Find(TypeName.StartsWith(TEXT("minecraft:")) ? TypeName.RightChop(10) : TypeName);
	return I && EntityDims.IsValidIndex(*I) ? FVector2f(EntityDims[*I].X, EntityDims[*I].Y) : FVector2f(0.6f, 1.8f);
}

float FMCGameplayData::DestroyProgress(uint32 State, int32 ItemId, const FMCPackComps* Own) const
{
	if (!Hardness.IsValidIndex((int32)State) || Hardness[State] == -1.0f) return 0.0f;
	const FMCItemInfo& I = Item(ItemId);
	const bool bTool = (I.Flags & FMCItemInfo::HasTool) != 0;
	const int32 Block = BlockId[State];
	float ToolSpeed = bTool ? I.Speed[Block] : 1.0f; bool bToolCorrect = bTool && I.Correct[Block];
	if (Own && Own->Gone.Contains(TEXT("tool"))) { ToolSpeed = 1.0f; bToolCorrect = false; }
	else if (Own && Own->Has.Contains(TEXT("tool"))) // Tool.getMiningSpeed, isCorrectForDrops: the first rule that has the block and says something about it
	{
		int32 Speed = 0, Correct = 0; ToolSpeed = Own->ToolSpeed; bToolCorrect = false;
		for (const FMCPackComps::FToolRule& Rule : Own->ToolRules) if (Rule.Tag.IsEmpty() ? Rule.Blocks.Contains(Block) : GMCTags.Has(TEXT("minecraft:block"), Rule.Tag, Block)) { if (Rule.Speed >= 0.0f && !Speed++) ToolSpeed = Rule.Speed; if (Rule.Correct >= 0 && !Correct++) bToolCorrect = Rule.Correct == 1; }
	}
	const bool bCorrect = !(StateFlags[State] & 1) || bToolCorrect;
	// Player.getDestroySpeed
	const FMCPlayerPhysics& P = GMCPlayer;
	float S = ToolSpeed;
	if (S > 1.0f) S += (float)P.AttrMiningEfficiency;
	const int32 Haste = FMath::Max(P.Haste, P.ConduitPower);
	if (Haste >= 0) S *= 1.0f + (Haste + 1) * 0.2f;
	if (P.MiningFatigue >= 0) S *= FMath::Pow(0.3f, (float)(P.MiningFatigue + 1));
	S *= (float)P.AttrBlockBreakSpeed;
	if (P.bEyeInWater) S *= (float)P.AttrSubmergedMining;
	if (!P.bOnGround) S /= 5.0f;
	return S / Hardness[State] / (bCorrect ? 30 : 100);
}

// ---------------------------------------------------------------- controller side

namespace
{
	const FMCPackComps* HeldComps() { const FMCHudState::FSlot& S = GMCHudState.Inventory[36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; return S.Count > 0 ? S.Ext.Pack.Get() : nullptr; }
	bool HeldCanDestroy(bool bCreative) // ItemStack.canDestroyBlock: with a sword in creative nothing breaks (Tool.canDestroyBlocksInCreative), with the debug stick nothing ever (DebugStickItem.java:29-35)
	{
		const FMCHudState::FSlot& S = GMCHudState.Inventory[36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; if (S.Count <= 0) return true; const FString N = MCItemModels::NameOf(S.ItemId); if (N == TEXT("debug_stick")) return false; if (!bCreative) return true;
		if (const FMCPackComps* C = S.Ext.Pack.Get()) { if (C->Gone.Contains(TEXT("tool"))) return true; if (C->Has.Contains(TEXT("tool"))) return C->bToolCreative; }
		return !(N.EndsWith(TEXT("_sword")) || N == TEXT("trident") || N == TEXT("mace")); // ToolMaterial.java:73-81, TridentItem.java:48, MaceItem.java:47
	}
	int32 HeldItem() { const FMCHudState::FSlot& S = GMCHudState.Inventory[36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; return S.Count > 0 ? S.ItemId : -1; }

	struct FPick { int32 Eid = -1; FString Type; FVector Loc = FVector::ZeroVector, EntityPos = FVector::ZeroVector; FMCBlockHit Block; };

	// LocalPlayer.pick: nearest of the block (block range) and an entity box (entity range).
	FPick Pick(const UMCConnection& C, const FVector& Eye, const FVector& Dir)
	{
		FPick R;
		const double BlockRange = GMCPlayer.AttrBlockRange, EntityRange = GMCPlayer.AttrEntityRange;
		// LocalPlayer.pick (:1260-1279): blocks up to the longer of the two ranges stop the look, then each kind has its own range (filterHitResult).
		double Max = FMath::Max(BlockRange, EntityRange); const bool bBlock = MCRaycastSeen(C, Eye, Dir, (float)Max, R.Block);
		if (bBlock) { Max = FVector::Dist(Eye, FVector(R.Block.PosX + R.Block.CursorX, R.Block.PosY + R.Block.CursorY, R.Block.PosZ + R.Block.CursorZ)); if (Max >= BlockRange) R.Block = FMCBlockHit(); }
		MCEntityPick::FHit H; if (!MCEntityPick::Look(C.EntityStore, Eye, Dir, Max, H)) return R;
		if (H.DistSqr >= EntityRange * EntityRange) { R.Block = FMCBlockHit(); return R; }
		const FMCEntityRecord* E = C.EntityStore.Find(H.Owner); R.Eid = H.Eid; R.Type = E ? E->TypeName : FString(); R.EntityPos = H.Pos; R.Loc = H.Loc;
		return R;
	}
}

// Q322: file-scope declaration before the anonymous namespace below, so calls from inside it link
// against the global definition (MCConnection.cpp:4667); the duplicate declaration at the bottom of
// this file (MCRiptideRelease) is the same function.
FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);

namespace
{
	// MultiPlayerGameMode.ensureHasSentCarriedItem (:307-313): index = getSelectedSlot(); if it changed
	// since the last send, send ServerboundSetCarriedItemPacket(index). Runs every client tick
	// (tick :293-294) and before every carried-item action (:232, :316, :385, :431, :449, :518, :524, :579).
	void McEnsureCarried(UMCConnection& Conn, FMCActionState& Act)
	{
		const int32 Index = FMath::Clamp(GMCHudState.SelectedSlot, 0, 8);
		if (Index != Act.CarriedIndex) { Act.CarriedIndex = Index; Conn.SendSetCarriedItem((int16)Index); }
	}

	// ItemCooldowns.isOnCooldown (ItemCooldowns.java:47-51, :73-75): an instance for the group exists and
	// EndTime > tickCount. Group = the USE_COOLDOWN component's cooldownGroup if present, else the item's
	// registry name (ItemCooldowns.getCooldownGroup :47-51, UseCooldown.java:17).
	bool MCPActOnCooldown(const FMCHudState::FSlot& S, const FString& ComponentGroup)
	{
		const FString Group = MCItemCooldownGroup(TEXT("minecraft:") + MCItemModels::NameOf(S.ItemId), ComponentGroup);
		const FMCItemCooldowns::FInstance* I = GMCHud.Cooldowns.Find(Group);
		return I && I->EndTime > GMCHud.Cooldowns.TickCount;
	}

	// WorldBorder.isWithinBounds (WorldBorder.java:196-200): x >= getMinX && x < getMaxX && z >= getMinZ && z < getMaxZ, margin 0.
	bool MCPActWithinBorder(int32 X, int32 Y, int32 Z)
	{
		return (double)X >= GMCHud.Border.MinX(0.0f) && (double)X < GMCHud.Border.MaxX(0.0f) && (double)Z >= GMCHud.Border.MinZ(0.0f) && (double)Z < GMCHud.Border.MaxZ(0.0f);
	}

	// What the Q322 scan captures from an item's DataComponentPatch: USE_COOLDOWN group (UseCooldown.java:17),
	// the six ATTACK_RANGE floats (AttackRange.java:27), the PIERCING optional sound (PiercingWeapon.java:25).
	// Q496 adds: binding_curse (the only PREVENT_ARMOR_CHANGE enchant, Enchantments.java:377-384), the EQUIPPABLE
	// slot + swappable (Equippable.java:63-87) and the CONSUMABLE fields (Consumable.java:49-61).
	FString MCPActSound(FMCReader& R) { const int32 Id = R.ReadVarInt(); if (Id > 0) return MCBlockFx::SoundName(Id - 1); const FString N = R.ReadUtf(); if (R.ReadBool()) R.ReadFloat(); return N; } // SoundEvent.STREAM_CODEC
	struct FMCPActComps { bool bHasCooldown = false; float CooldownSeconds = 0.0f; FString CooldownGroup; bool bHasRange = false; float Range[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f }; bool bHasPiercing = false; FString PierceSound; bool bBindingCurse = false; bool bHasEquippable = false; int32 EquippableSlot = -1; bool bEquippableSwappable = false; bool bHasConsumable = false; float ConsumeSeconds = 1.6f; bool bConsumeSound = false; FString ConsumeSoundName; bool bConsumeParticles = true; };

	static bool MCPActSkipPatch(FMCReader& R, FMCPActComps* Out); // forward: nested ItemStackTemplate patches (ItemStackTemplate.java:35) pass null

	// Layout dups MCHud.cpp:703-1003 (the statics there are not linkable).
	static bool MCPActHolderSet(FMCReader& R) // ByteBufCodecs.java:712-730
	{
		const int32 N = R.ReadVarInt(); // the count + 1; 0 = a tag name (ByteBufCodecs.java:718-722)
		if (N == 0) { R.ReadUtf(); return true; }
		for (int32 i = 1; i < N; ++i) R.ReadVarInt();
		return true;
	}

	static bool MCPActMobEffect(FMCReader& R) // MobEffectInstance.java:36-38 + Details :426-443, optional() = BOOL flag first
	{
		R.ReadVarInt();
		for (;;)
		{
			R.ReadVarInt(); R.ReadVarInt();
			R.ReadBool(); R.ReadBool(); R.ReadBool();
			if (!R.ReadBool()) return true;
		}
	}

	static bool MCPActConsumeEffect(FMCReader& R) // ConsumeEffect.java:16-40 registry varint dispatch
	{
		const int32 Type = R.ReadVarInt();
		switch (Type)
		{
		case 0: { const int32 N = R.ReadVarInt(); for (int32 i = 0; i < N; ++i) if (!MCPActMobEffect(R)) return false; R.ReadFloat(); return true; } // apply_effects
		case 1: return MCPActHolderSet(R); // remove_effects
		case 2: return true; // clear_all_effects: unit
		case 3: R.ReadFloat(); R.ReadBool(); return true; // teleport_randomly
		case 4: R.SkipSound(); return true; // play_sound
		}
		return false;
	}

	static bool MCPActBook(FMCReader& R, const FString& Name) // book contents are MC_COMP_NBT_TAGGED but not NBT (MCItemValues.cpp:55-59)
	{
		if (Name == TEXT("writable_book_content"))
		{
			const int32 N = FMath::Min(R.ReadVarInt(), 100); // list(100) (WritableBookContent.java:22)
			for (int32 i = 0; i < N; ++i) { R.ReadUtf(); if (R.ReadBool()) R.ReadUtf(); } // Filterable page (Filterable.java:21-23)
			return true;
		}
		R.ReadUtf(); if (R.ReadBool()) R.ReadUtf(); // Filterable title (WrittenBookContent.java:55-56)
		R.ReadUtf(); // author (:57-58)
		R.ReadVarInt(); // generation (:59-60)
		const int32 N = R.ReadVarInt(); // list() of Filterable<Component> (:61-62)
		for (int32 i = 0; i < N; ++i)
		{
			FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false;
			if (R.ReadBool()) { FNbtTag F; if (!FMCNbt_ReadTag(R, F, true)) return false; }
		}
		R.ReadBool(); // resolved (:63-64)
		return true;
	}

	static bool MCPActSkipPayload(FMCReader& R, uint8 Kind, const FString& Name, FMCPActComps* Out)
	{
		static const TSet<FString> Whole = { TEXT("intangible_projectile"), TEXT("dispense_behavior"), TEXT("can_place_on"), TEXT("can_break"), TEXT("provides_trim_material"), TEXT("jukebox_playable"), TEXT("painting/variant"), TEXT("mob_visibility"),
			TEXT("container"), TEXT("compostable"), TEXT("cooking_fuel"), TEXT("brewing_fuel"), TEXT("instrument"), TEXT("trim"), TEXT("break_sound"), TEXT("banner_patterns") }; // more on the wire than the kind of the table says, as in FMC_InvSkipCompPayload (Net/MCConnection.cpp)
		if (Whole.Contains(Name)) { int32 Hash = 0; bool bExact = true; return MCItemHash_Component(R, Name, Hash, bExact); }
		switch (Kind)
		{
		case MCItemIcons::MC_COMP_UNIT: return true;
		case MCItemIcons::MC_COMP_VARINT: R.ReadVarInt(); return true;
		case MCItemIcons::MC_COMP_BOOL: R.ReadBool(); return true;
		case MCItemIcons::MC_COMP_FLOAT: R.ReadFloat(); return true;
		case MCItemIcons::MC_COMP_INT32: R.ReadInt(); return true;
		case MCItemIcons::MC_COMP_IDENT: R.ReadUtf(); return true;
		case MCItemIcons::MC_COMP_REG_VARINT: R.ReadVarInt(); return true;
		case MCItemIcons::MC_COMP_HOLDER_SET: return MCPActHolderSet(R);
		case MCItemIcons::MC_COMP_NBT_TAGGED:
			if (Name == TEXT("writable_book_content") || Name == TEXT("written_book_content")) return MCPActBook(R, Name);
			{ FNbtTag T; return FMCNbt_ReadTag(R, T, true); }
		case MCItemIcons::MC_COMP_NBT_LIST:
		{
			const int32 N = R.ReadVarInt();
			for (int32 i = 0; i < N; ++i) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; }
			return true;
		}
		case MCItemIcons::MC_COMP_ENCH_MAP: // ItemEnchantments.java:38-40
		{
			const int32 N = R.ReadVarInt();
			for (int32 i = 0; i < N; ++i) { const int32 Hold = R.ReadVarInt(); R.ReadVarInt(); if (!Out) continue; const FNbtTag* D = MCReg_At(TEXT("enchantment"), Hold); if (D ? MCReg_Get(D, TEXT("effects.minecraft:prevent_armor_change")) != nullptr : MCEntity_RegistryName(TEXT("minecraft:enchantment"), Hold) == TEXT("minecraft:binding_curse")) Out->bBindingCurse = true; } // PREVENT_ARMOR_CHANGE: of the core pack only binding_curse has it (Enchantments.java:377-384)
			return true;
		}
		case MCItemIcons::MC_COMP_FOOD: R.ReadVarInt(); R.ReadFloat(); R.ReadBool(); return true; // FoodProperties.java:30-37
		case MCItemIcons::MC_COMP_CONSUMABLE: // Consumable.java:49-61
		{
			const float Secs = R.ReadFloat();
			R.ReadVarInt(); // animation
			const bool bSnd = R.ReadBool(); const FString Snd = bSnd ? MCPActSound(R) : FString();
			const bool bParts = R.ReadBool();
			const int32 N = R.ReadVarInt();
			for (int32 i = 0; i < N; ++i) if (!MCPActConsumeEffect(R)) return false;
			if (Out) { Out->bHasConsumable = true; Out->ConsumeSeconds = Secs; Out->bConsumeSound = bSnd; Out->ConsumeSoundName = Snd; Out->bConsumeParticles = bParts; }
			return true;
		}
		case MCItemIcons::MC_COMP_TOOL: // Tool.java:27-35 + Rule :68-76
		{
			const int32 Rules = R.ReadVarInt();
			for (int32 i = 0; i < Rules; ++i)
			{
				if (!MCPActHolderSet(R)) return false;
				if (R.ReadBool()) R.ReadFloat();
				if (R.ReadBool()) R.ReadBool();
			}
			R.ReadFloat(); R.ReadVarInt(); R.ReadBool();
			return true;
		}
		case MCItemIcons::MC_COMP_WEAPON: R.ReadVarInt(); R.ReadFloat(); return true; // Weapon.java:19-21
		case MCItemIcons::MC_COMP_ATTRMOD: // ItemAttributeModifiers.java:39-40, Entry :126-135
		{
			const int32 N = R.ReadVarInt();
			for (int32 i = 0; i < N; ++i)
			{
				R.ReadVarInt(); R.ReadUtf(); R.ReadDouble(); R.ReadVarInt(); R.ReadVarInt();
				const int32 Disp = R.ReadVarInt();
				if (Disp == 2) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; }
			}
			return true;
		}
		case MCItemIcons::MC_COMP_EQUIPPABLE: // Equippable.java:63-87
		{
			const int32 Slot = R.ReadVarInt();
			if (R.ReadBool()) R.SkipSound();
			if (R.ReadBool()) R.ReadUtf();
			if (R.ReadBool()) R.ReadUtf();
			if (R.ReadBool()) if (!MCPActHolderSet(R)) return false;
			bool bSwappable = false;
			for (int32 i = 0; i < 5; ++i) { const bool b = R.ReadBool(); if (i == 1) bSwappable = b; } // dispensable, swappable, damageOnHurt, equipOnInteract, canBeSheared (:74-83)
			if (R.ReadBool()) R.SkipSound();
			if (Out) { Out->bHasEquippable = true; Out->EquippableSlot = Slot; Out->bEquippableSwappable = bSwappable; }
			return true;
		}
		case MCItemIcons::MC_COMP_SWING: R.ReadVarInt(); R.ReadVarInt(); return true; // SwingAnimation.java:20-22
		case MCItemIcons::MC_COMP_TRIM: R.ReadVarInt(); R.ReadVarInt(); return true;
		case MCItemIcons::MC_COMP_BLOCK_STATE: // BlockItemStateProperties.java:28-33
		{
			const int32 N = R.ReadVarInt();
			for (int32 i = 0; i < N; ++i) { R.ReadUtf(); R.ReadUtf(); }
			return true;
		}
		case MCItemIcons::MC_COMP_LODESTONE: // LodestoneTracker.java:22-24
			if (R.ReadBool()) { R.ReadUtf(); R.ReadLong(); }
			R.ReadBool();
			return true;
		case MCItemIcons::MC_COMP_TYPED_ENTITY:
			R.ReadVarInt();
			{ FNbtTag T; return FMCNbt_ReadTag(R, T, true); }
		case MCItemIcons::MC_COMP_SIGN_TEXT: // SignText.java:39-47: fixedSizeList(4) NBT (no count) + optional(4) + DyeColor + BOOL
		{
			for (int32 i = 0; i < 4; ++i) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; }
			if (R.ReadBool()) for (int32 i = 0; i < 4; ++i) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; }
			R.ReadVarInt(); R.ReadBool();
			return true;
		}
		case MCItemIcons::MC_COMP_FIREWORKS: // Fireworks.java:26-28
		{
			R.ReadVarInt();
			for (int32 N = FMath::Min(R.ReadVarInt(), 256); N > 0; --N)
			{
				R.ReadVarInt();
				for (int32 L = FMath::Min(R.ReadVarInt(), 4096); L > 0; --L) R.ReadInt();
				for (int32 L = FMath::Min(R.ReadVarInt(), 4096); L > 0; --L) R.ReadInt();
				R.ReadBool(); R.ReadBool();
			}
			return true;
		}
		case MCItemIcons::MC_COMP_FIREWORK_EXP: // FireworkExplosion.java:40-47
		{
			R.ReadVarInt();
			const int32 L = R.ReadVarInt(); for (int32 j = 0; j < L; ++j) R.ReadInt();
			const int32 E = R.ReadVarInt(); for (int32 j = 0; j < E; ++j) R.ReadInt();
			R.ReadBool(); R.ReadBool();
			return true;
		}
		case MCItemIcons::MC_COMP_BANNER_PATTERNS: // BannerPatternLayers.java:30-32
		{
			const int32 N = R.ReadVarInt();
			for (int32 i = 0; i < N; ++i) { R.ReadVarInt(); R.ReadVarInt(); }
			return true;
		}
		case MCItemIcons::MC_COMP_POTION: // PotionContents.java:59-67
		{
			if (R.ReadBool()) R.ReadVarInt();
			if (R.ReadBool()) R.ReadInt();
			const int32 N = R.ReadVarInt();
			for (int32 i = 0; i < N; ++i) if (!MCPActMobEffect(R)) return false;
			if (R.ReadBool()) R.ReadUtf();
			return true;
		}
		case MCItemIcons::MC_COMP_STEW: // SuspiciousStewEffects.java:30-32
		{
			const int32 N = R.ReadVarInt();
			for (int32 i = 0; i < N; ++i) { R.ReadVarInt(); R.ReadVarInt(); }
			return true;
		}
		case MCItemIcons::MC_COMP_BEE_LIST: // list(TYPED_ENTITY varint + NBT + VAR_INT + VAR_INT) (MCConnection.cpp:2000-2012)
		{
			const int32 N = R.ReadVarInt();
			for (int32 i = 0; i < N; ++i)
			{
				R.ReadVarInt();
				FNbtTag T;
				if (!FMCNbt_ReadTag(R, T, true)) return false;
				R.ReadVarInt(); R.ReadVarInt();
			}
			return true;
		}
		case MCItemIcons::MC_COMP_ITEM_TEMPLATE: // ItemStackTemplate.java:30-37
			R.ReadVarInt(); R.ReadVarInt();
			return MCPActSkipPatch(R, nullptr);
		case MCItemIcons::MC_COMP_ITEM_TEMPLATE_LIST: // MCConnection.cpp:2018-2029
		{
			const int32 N = R.ReadVarInt();
			for (int32 i = 0; i < N; ++i) { R.ReadVarInt(); R.ReadVarInt(); if (!MCPActSkipPatch(R, nullptr)) return false; }
			return true;
		}
		case MCItemIcons::MC_COMP_ITEM_TEMPLATE_OPT_LIST: // MCConnection.cpp:2030-2040
			if (R.ReadBool())
			{
				const int32 N = R.ReadVarInt();
				for (int32 i = 0; i < N; ++i) { R.ReadVarInt(); R.ReadVarInt(); if (!MCPActSkipPatch(R, nullptr)) return false; }
			}
			return true;
		case MCItemIcons::MC_COMP_USE_COOLDOWN: // UseCooldown.java:23-25: FLOAT seconds + optional(STRING) group
			{ const float Secs = R.ReadFloat(); if (Out) Out->CooldownSeconds = Secs; }
			if (R.ReadBool()) { const FString G = R.ReadUtf(); if (Out) { Out->bHasCooldown = true; Out->CooldownGroup = G; } }
			else if (Out) Out->bHasCooldown = true;
			return true;
		case MCItemIcons::MC_COMP_USE_EFFECTS: R.ReadBool(); R.ReadBool(); R.ReadFloat(); return true; // UseEffects.java:19-23
		case MCItemIcons::MC_COMP_DEATH_PROT: // DeathProtection.java:22-24
		{
			const int32 N = R.ReadVarInt();
			for (int32 i = 0; i < N; ++i) if (!MCPActConsumeEffect(R)) return false;
			return true;
		}
		case MCItemIcons::MC_COMP_ATTACK_RANGE: // AttackRange.java:39-53: six floats, captured on the top level only
			for (int32 i = 0; i < 6; ++i) { const float F = R.ReadFloat(); if (Out) { Out->Range[i] = F; Out->bHasRange = true; } }
			return true;
		case MCItemIcons::MC_COMP_PIERCING: // PiercingWeapon.java:35-45: two BOOLs + optional sound + optional hit_sound
			R.ReadBool(); R.ReadBool();
			if (R.ReadBool()) { const FString Snd = MCPActSound(R); if (Out && Out->PierceSound.IsEmpty()) { Out->bHasPiercing = true; Out->PierceSound = Snd; } }
			if (R.ReadBool()) R.SkipSound(); // hit_sound: played by the server's stabAttack (PiercingWeapon.java:52-55, :85-87)
			if (Out) Out->bHasPiercing = true;
			return true;
		case MCItemIcons::MC_COMP_KINETIC: // KineticWeapon.java:56-75 + Condition
		{
			R.ReadVarInt(); R.ReadVarInt();
			for (int32 i = 0; i < 3; ++i)
				if (R.ReadBool()) { R.ReadVarInt(); R.ReadFloat(); R.ReadFloat(); }
			R.ReadFloat(); R.ReadFloat();
			if (R.ReadBool()) R.SkipSound();
			if (R.ReadBool()) R.SkipSound();
			return true;
		}
		case MCItemIcons::MC_COMP_BLOCKS_ATKS: // BlocksAttacks.java:52-67 + DamageReduction :139-149 + ItemDamageFunction :170-176
		{
			R.ReadFloat(); R.ReadFloat();
			const int32 N = R.ReadVarInt();
			for (int32 i = 0; i < N; ++i)
			{
				R.ReadFloat();
				if (R.ReadBool()) if (!MCPActHolderSet(R)) return false;
				R.ReadFloat(); R.ReadFloat();
			}
			R.ReadFloat(); R.ReadFloat(); R.ReadFloat();
			if (R.ReadBool()) if (!MCPActHolderSet(R)) return false;
			if (R.ReadBool()) R.SkipSound();
			if (R.ReadBool()) R.SkipSound();
			return true;
		}
		case MCItemIcons::MC_COMP_TOOLTIP_DISPLAY: // TooltipDisplay.java:26-33
		{
			R.ReadBool(); R.ReadBool();
			const int32 N = R.ReadVarInt();
			for (int32 i = 0; i < N; ++i) R.ReadVarInt();
			return true;
		}
		case MCItemIcons::MC_COMP_CMD: // CustomModelData.java:23-33
		{
			const int32 F = R.ReadVarInt(); for (int32 i = 0; i < F; ++i) R.ReadFloat();
			const int32 B = R.ReadVarInt(); for (int32 i = 0; i < B; ++i) R.ReadBool();
			const int32 S = R.ReadVarInt(); for (int32 i = 0; i < S; ++i) R.ReadUtf();
			const int32 C = R.ReadVarInt(); for (int32 i = 0; i < C; ++i) R.ReadInt();
			return true;
		}
		case MCItemIcons::MC_COMP_PROFILE: // ResolvableProfile.java:36-40 + PlayerSkin.java:49-58
		{
			const int32 Sel = R.ReadVarInt();
			if (Sel == 0) { R.ReadUUID(); R.ReadUtf(); }
			else { if (R.ReadBool()) R.ReadUtf(); if (R.ReadBool()) R.ReadUUID(); }
			const int32 P = R.ReadVarInt();
			for (int32 i = 0; i < P; ++i) { R.ReadUtf(); R.ReadUtf(); if (R.ReadBool()) R.ReadUtf(); }
			if (R.ReadBool()) R.ReadUtf();
			if (R.ReadBool()) R.ReadUtf();
			if (R.ReadBool()) R.ReadUtf();
			if (R.ReadBool()) R.ReadBool();
			return true;
		}
		case MCItemIcons::MC_COMP_POT_DECORATIONS: // PotDecorations.java:35-43: 4 x optional(ItemStackTemplate)
			for (int32 i = 0; i < 4; ++i)
				if (R.ReadBool()) { R.ReadVarInt(); R.ReadVarInt(); if (!MCPActSkipPatch(R, nullptr)) return false; }
			return true;
		case MCItemIcons::MC_COMP_RESOLVABLE_INT: // either(BOOL | VAR_INT) (MCConnection.cpp:2145-2147)
			if (R.ReadVarInt() == 0) R.ReadBool(); else R.ReadVarInt();
			return true;
		}
		return false; // every MCItemIcons::MC_COMP_* kind is handled above
	}

	// One DataComponentPatch (DataComponentPatch.java:64-93): VarInt positiveCount + negativeCount;
	// positive = VarInt type id + payload; negative = type id only. Dup of MCHud.cpp:1007-1019.
	static bool MCPActSkipPatch(FMCReader& R, FMCPActComps* Out)
	{
		const int32 PosCount = R.ReadVarInt();
		const int32 NegCount = R.ReadVarInt();
		for (int32 i = 0; i < PosCount; ++i)
		{
			const int32 TypeId = R.ReadVarInt();
			if (TypeId < 0 || TypeId >= (int32)MCItemIcons::GCompTypeCount) return false;
			if (!MCPActSkipPayload(R, MCItemIcons::GCompTypes[TypeId].Kind, FString(UTF8_TO_TCHAR(MCItemIcons::GCompTypes[TypeId].Name)), Out)) return false;
		}
		for (int32 i = 0; i < NegCount; ++i) R.ReadVarInt();
		return true;
	}

	// Scan the slot's raw patch (FSlot.Ext.Patch, captured at MCConnection.cpp:2475-2481) for the three
	// components Q322 gates on. Empty or truncated patch -> defaults (no component present).
	FMCPActComps MCPActScan(const TArray<uint8>& Patch)
	{
		FMCPActComps Out;
		if (Patch.Num() == 0) return FMCPActComps();
		FMCReader R(Patch.GetData(), Patch.Num()); // named local like the dup at MCHud.cpp:1025: the inline temporary did not bind to MCPActSkipPatch's FMCReader& (C2664)
		if (!MCPActSkipPatch(R, &Out)) return FMCPActComps();
		return Out;
	}

	// Item.use as the client predicts it. The numbers follow InteractionResult.
	enum { USE_PASS, USE_FAIL, USE_CONSUME, USE_SUCCESS, USE_SERVER }; // consume: success without a swing, server: the server swings the arm

	// Q496: the item's default EQUIPPABLE by name. The wire patch carries only NON-default components
	// (Item.Properties.component, Item.java :582), so the armour/elytra/shield/head defaults are absent
	// from Ext.Patch. Slot ids per EquipmentSlot.java: FEET 1, LEGS 2, CHEST 3, HEAD 4, OFFHAND 5, BODY 6, SADDLE 7.
	// OutAllowed false -> canBeEquippedBy(player) is false (Equippable.java :172-174): the allowed holder sets
	// (CAN_WEAR_HORSE_ARMOR / WOLF / CAN_WEAR_NAUTILUS_ARMOR / CAN_EQUIP_SADDLE / CAN_EQUIP_HARNESS) never
	// contain the player, so those pieces PASS from the hand. Returns false when the item has no EQUIPPABLE.
	bool MCPActDefaultEquippable(const FString& N, int32& OutSlot, bool& OutSwappable, bool& OutAllowed)
	{
		OutAllowed = true;
		if (N.EndsWith(TEXT("_helmet"))) { OutSlot = 4; OutSwappable = true; return true; } // humanoidArmor (Item.java :578-585), turtle_helmet included (Items.java :1544-1546)
		if (N.EndsWith(TEXT("_chestplate")) || N == TEXT("elytra")) { OutSlot = 3; OutSwappable = true; return true; } // elytra (Items.java :1496-1505)
		if (N.EndsWith(TEXT("_leggings"))) { OutSlot = 2; OutSwappable = true; return true; }
		if (N.EndsWith(TEXT("_boots"))) { OutSlot = 1; OutSwappable = true; return true; }
		if (N == TEXT("shield")) { OutSlot = 5; OutSwappable = false; return true; } // equippableUnswappable(OFFHAND) (Items.java :2413-2420)
		if (N == TEXT("carved_pumpkin")) { OutSlot = 4; OutSwappable = false; return true; } // HEAD, setSwappable(false) (Items.java :853-863)
		if (N.EndsWith(TEXT("_skull")) || N.EndsWith(TEXT("_head"))) { OutSlot = 4; OutSwappable = false; return true; } // mob heads equippableUnswappable(HEAD) (Items.java :2243-2300)
		if (N.EndsWith(TEXT("_horse_armor"))) { OutSlot = 6; OutSwappable = true; OutAllowed = false; return true; } // CAN_WEAR_HORSE_ARMOR (Item.java :606-621)
		if (N == TEXT("wolf_armor")) { OutSlot = 6; OutSwappable = true; OutAllowed = false; return true; } // HolderSet.direct(WOLF) (Item.java :587-604)
		if (N.EndsWith(TEXT("_nautilus_armor"))) { OutSlot = 6; OutSwappable = true; OutAllowed = false; return true; } // CAN_WEAR_NAUTILUS_ARMOR (Item.java :623-639)
		if (N == TEXT("saddle")) { OutSlot = 7; OutSwappable = true; OutAllowed = false; return true; } // CAN_EQUIP_SADDLE (Equippable.java :99-108)
		if (N.EndsWith(TEXT("_harness"))) { OutSlot = 6; OutSwappable = true; OutAllowed = false; return true; } // CAN_EQUIP_HARNESS, "<color>_harness" (Equippable.java :110-119, ItemIds.java :474)
		return false;
	}

	// Q496: Inventory.add (Inventory.java :251-292) for the swapped-out armour piece: a damaged piece takes
	// a free slot only (:261-275), otherwise merge into matching stacks then a free slot (:277-292); creative
	// voids the remainder (:287-289). False -> player.drop (:144-146, Prediction.PREDICTED).
	bool MCPActAddToInventory(const FMCHudState::FSlot& Item, bool bCreative)
	{
		if (Item.Count <= 0) return false; // :256-258 an empty stack is never added
		auto Main = [](int32 i) -> FMCHudState::FSlot& { return GMCHudState.Inventory[i < 9 ? 36 + i : i]; }; // Inventory.items order: the hotbar, then the 27 main slots; never the crafting or armour slots
		if (Item.MaxDamage > 0 && Item.Damage > 0) // :261 isDamaged (ItemStack.java :425-431)
		{
			for (int32 i = 0; i < 36; ++i) if (FMCHudState::FSlot& A = Main(i); A.Count <= 0) { A = Item; return true; } // :262-269 getFreeSlot
			return bCreative; // :270-274 creative voids it, else false -> drop
		}
		int32 Left = Item.Count;
		const int32 Max = MCItem_MaxStack(Item.ItemId); // getMaxStackSize
		for (int32 i = 0; i < 36; ++i) if (FMCHudState::FSlot& A = Main(i); Left > 0 && A.Count > 0 && A.ItemId == Item.ItemId && A.Ext == Item.Ext) { const int32 Move = FMath::Min(Left, FMath::Max(0, Max - A.Count)); A.Count += Move; Left -= Move; } // addResource merge (:277-285)
		for (int32 i = 0; i < 36; ++i) if (FMCHudState::FSlot& A = Main(i); Left > 0 && A.Count <= 0) { A = Item; A.Count = Left; Left = 0; } // then a free slot
		if (Left > 0 && bCreative) return true; // :287-289 creative: the rest is voided
		return Left <= 0;
	}

	// Q496: Equippable.swapWithEquipmentSlot (Equippable.java :125-155), predicted on the client like every
	// other Item.use (MultiPlayerGameMode.java :395-405). canUseSlot is true for the player (LivingEntity.java
	// :2288-2290, Player does not override it). The equip sound comes from the server, none is played here.
	int32 MCPActEquipSwap(int32 Hand, int32 SlotId, bool bCreative)
	{
		const int32 HandSlot = Hand ? 45 : 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8); // MCHandItem slot math (MCHand.cpp :66)
		FMCHudState::FSlot& InHand = GMCHudState.Inventory[HandSlot];
		const int32 ArmIdx = SlotId == 5 ? 45 : 9 - SlotId; // OFFHAND 5 -> 45; HEAD 4 -> 5, CHEST 3 -> 6, LEGS 2 -> 7, FEET 1 -> 8 (InventoryMenu.java :46 SLOT_IDS)
		FMCHudState::FSlot& Arm = GMCHudState.Inventory[ArmIdx];
		const bool bCurse = MCPActScan(Arm.Ext.Patch).bBindingCurse; // EnchantmentHelper.has PREVENT_ARMOR_CHANGE (:128)
		if ((bCurse && !bCreative) || (InHand.ItemId == Arm.ItemId && InHand.Ext == Arm.Ext)) return USE_FAIL; // :128-129 isSameItemSameComponents (ItemStack.java :645-651), :150
		if (InHand.Count <= 1) // :134-138
		{
			const FMCHudState::FSlot OldArm = Arm;
			Arm = InHand; // :136-137 swappedToEquipment = creative ? inHand.copy()
			if (!bCreative) InHand = FMCHudState::FSlot(); // copyAndClear empties the held stack
			if (OldArm.Count > 0) GMCHudState.Inventory[HandSlot] = OldArm; // :135 swappedToHand = the armour piece; MultiPlayerGameMode.java :403-404 writes the hand only when it is a different stack
			return USE_SUCCESS; // :138 SUCCESS.heldItemTransformedTo(swappedToHand)
		}
		const FMCHudState::FSlot ToInv = Arm; // :141 swappedToInventory = inEquipmentSlot.copyAndClear()
		Arm = InHand; Arm.Count = 1; // :142-143 swappedToEquipment = inHand.consumeAndReturn(1) (ItemStack.java :1108-1112), setItemSlot
		if (!bCreative) --InHand.Count; // consume(1) shrinks unless creative (ItemStack.java :1102-1106)
		MCPActAddToInventory(ToInv, bCreative); // :144-146 the old piece joins the inventory or is dropped
		return USE_SUCCESS; // :148 heldItemTransformedTo(inHand): the same stack, the hand slot already holds it
	}

	// Q496: Item.use :209-211 — the EQUIPPABLE branch of the use switch. The patch carries the component when
	// it is not the item default; otherwise the name-based defaults apply. USE_PASS when there is nothing to swap.
	int32 MCPActEquipmentUse(const FString& N, const FMCPActComps& UC, int32 Hand, bool bCreative)
	{
		int32 Slot = -1; bool bSwappable = false, bAllowed = true;
		if (UC.bHasEquippable) { Slot = UC.EquippableSlot; bSwappable = UC.bEquippableSwappable; }
		else if (!MCPActDefaultEquippable(N, Slot, bSwappable, bAllowed)) return USE_PASS; // no EQUIPPABLE component
		if (!bSwappable || !bAllowed) return USE_PASS; // :210 swappable gate, :126 canBeEquippedBy(player)
		return MCPActEquipSwap(Hand, Slot, bCreative);
	}

	// Wire id of a namespaced block name in the synced minecraft:block registry (GRegistryNames order =
	// wire order, rebuilt per join, MCConnection.cpp:4667, :4673); -1 when unknown.
	int32 MCPActBlockWireId(const FString& Namespaced)
	{
		for (int32 Id = 0; Id < 65536; ++Id)
		{
			const FString N = MCEntity_RegistryName(TEXT("minecraft:block"), Id);
			if (N.IsEmpty()) break; // registry entries are non-empty; the first empty one ends the synced list
			if (N == Namespaced) return Id;
		}
		return -1;
	}

	// BlockPredicate.matchesState (BlockPredicate.java:81-83) + StatePropertiesPredicate.matches
	// (:119-122): every property the predicate lists must be present on the block state and match.
	// ExactMatcher = string equality (:96-108); RangedMatcher = optional min/max strings compared with
	// String.compareTo (:130-165). A null matcher never matches (:119-122).
	bool MCPActStatePropsMatch(const FMCBlockState& BS, const FNbtTag& Pred)
	{
		if (Pred.Type != ENbtType::Compound) return true; // StatePropertiesPredicate.ALL
		for (const TPair<FString, TUniquePtr<FNbtTag>>& KV : Pred.Compound)
		{
			const FNbtTag* V = KV.Value.Get();
			if (!V) return false;
			const FString* Have = BS.Props.Find(KV.Key);
			if (!Have) return false; // PropertyMatcher: property absent on the state -> false (:113-117)
			if (V->Type == ENbtType::String) { if (V->Str != *Have) return false; continue; }
			if (V->Type == ENbtType::Compound)
			{
				const FNbtTag* Min = V->Find(TEXT("min")), * Max = V->Find(TEXT("max"));
				if (Min && Min->Type == ENbtType::String && Min->Str.Compare(*Have) > 0) return false;
				if (Max && Max->Type == ENbtType::String && Max->Str.Compare(*Have) < 0) return false;
				continue;
			}
			return false; // any other matcher shape cannot match on the client
		}
		return true;
	}

	// One BlockPredicate against the clicked block. "blocks" is required for a match
	// (BlockPredicate.java:81-83); its HolderSet NBT shape is a single Identifier string, a list of
	// strings, or {"tag": path}. A present "nbt" never matches on the client: BlockInWorld.getEntity()
	// is null for synced blocks (BlockInWorld.java:32-39, BlockPredicate.java:91-93).
	bool MCPActBlockPredMatch(const FMCBlockState& BS, const FNbtTag& Pred)
	{
		if (Pred.Type != ENbtType::Compound) return false;
		const FNbtTag* Blocks = Pred.Find(TEXT("blocks"));
		if (!Blocks) return false;
		const int32 WireId = MCPActBlockWireId(TEXT("minecraft:") + BS.Name); // FMCBlockState.Name is namespace-stripped
		if (WireId < 0) return false;
		auto IsEntry = [&](const FNbtTag& E)
		{
			if (E.Type == ENbtType::String) return E.Str.StartsWith(TEXT("#")) ? GMCTags.Has(TEXT("minecraft:block"), E.Str.Mid(1), WireId) : MCPActBlockWireId(E.Str) == WireId; // HolderSetCodec: "#tag" or ids
			if (E.Type == ENbtType::Compound) { const FNbtTag* Tag = E.Find(TEXT("tag")); return Tag && Tag->Type == ENbtType::String && GMCTags.Has(TEXT("minecraft:block"), Tag->Str, WireId); }
			return false;
		};
		bool bMatch = false;
		if (Blocks->Type == ENbtType::List) { for (const TUniquePtr<FNbtTag>& E : Blocks->List) if (E && IsEntry(*E)) { bMatch = true; break; } }
		else bMatch = IsEntry(*Blocks);
		if (!bMatch) return false;
		if (Pred.Find(TEXT("nbt"))) return false; // matchesBlockEntityData: client entity is null
		const FNbtTag* StateProps = Pred.Find(TEXT("state"));
		return StateProps ? MCPActStatePropsMatch(BS, *StateProps) : true;
	}

	// Player.blockActionRestricted (Player.java:195-210), ADVENTURE branch only — SPECTATOR returns true
	// earlier (:200-202) and ADVENTURE mayBuild is false (the abilities flag is not synced; the project
	// derives it from the game type, MCUnrealPlayerController.cpp:1517). Empty main hand, or no
	// can_break predicate matches the block (ItemStack.java:1062-1065, AdventureModePredicate.java:77-95).
	// bPlace: ItemStack.canPlaceOnBlockInAdventureMode, the same test with can_place_on.
	bool MCPActAdventureRestricted(const FMCHudState::FSlot& S, uint32 State, bool bPlace = false)
	{
		if (S.ItemId <= 0 || S.Count <= 0) return true; // itemStack.isEmpty() (Player.java:209)
		FMCItemValues V;
		V.Read(S, [](const FNbtTag&) { return FMCRichText(); }); // can_break only; the Component text is irrelevant here
		if (bPlace) { V.bHasCanBreak = V.bHasCanPlaceOn; V.CanBreak = MoveTemp(V.CanPlaceOn); }
		if (!V.bHasCanBreak) return true; // canBreak null -> canBreakBlockInAdventureMode false (ItemStack.java:1062-1065)
		const FMCBlockState* BS = GMCBlockRegistry.GetState(State);
		if (!BS) return true; // unknown state matches no predicate
		// AdventureModePredicate.CODEC = compactListCodec (AdventureModePredicate.java:26-29): a single
		// predicate compound, or a non-empty list of them; any match lets the block break (:85-91).
		if (V.CanBreak.Type == ENbtType::Compound) return !MCPActBlockPredMatch(*BS, V.CanBreak);
		if (V.CanBreak.Type == ENbtType::List)
		{
			for (const TUniquePtr<FNbtTag>& E : V.CanBreak.List) if (E && MCPActBlockPredMatch(*BS, *E)) return false;
			return true;
		}
		return true;
	}
}

// Q217b: Minecraft.pickBlockOrEntity (c264 Minecraft.java:2541-2554): hitResult != MISS ->
// includeData = hasControlDown (:2543); BlockHitResult -> handlePickItemFromBlock, EntityHitResult
// -> handlePickItemFromEntity (MultiPlayerGameMode.java:564-570, one packet each, no prediction).
void MCPickBlockOrEntity(AMCUnrealPlayerController* PC)
{
	UMCConnection* Conn = PC ? PC->Connection : nullptr;
	if (!Conn || !Conn->IsInPlay()) return;
	// Same eye/look vector as TickMcActions (MCActions.cpp:458-460) — the crosshair target.
	const FVector Eye(PC->McX, PC->McY + (double)GMCPlayer.EyeHeight(), PC->McZ);
	const double PickPR = FMath::DegreesToRadians((double)PC->McPitch), PickYR = FMath::DegreesToRadians((double)PC->McYaw);
	const FVector Dir(-FMath::Sin(PickYR) * FMath::Cos(PickPR), -FMath::Sin(PickPR), FMath::Cos(PickYR) * FMath::Cos(PickPR));
	const FPick P = Pick(*Conn, Eye, Dir); // LocalPlayer.pick: nearest of block and entity box
	const bool bCtrl = PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl); // hasControlDown (:2543)
	FMCWriter W;
	uint8 PacketId = 0;
	if (P.Eid >= 0) // EntityHitResult (:2548-2550) -> ServerboundPickItemFromEntityPacket
	{
		PacketId = MC264::PLAY_SB_PICK_ITEM_FROM_ENTITY; // id 0x25, GameProtocols.java:106 order 37
		W.WriteVarInt(P.Eid); // VAR_INT id (ServerboundPickItemFromEntityPacket.java:11)
		W.WriteByte(bCtrl ? 1 : 0); // BOOL includeData (:13)
	}
	else if (P.Block.bHit) // BlockHitResult (:2545-2547) -> ServerboundPickItemFromBlockPacket
	{
		PacketId = MC264::PLAY_SB_PICK_ITEM_FROM_BLOCK; // id 0x24, GameProtocols.java:105 order 36
		// BlockPos.STREAM_CODEC = writeBlockPos = packed long (BlockPos.java:35-41,103-107; same
		// packing as FMC_PackBlockPos, MCConnection.cpp:4084-4087).
		W.WriteLong(((int64)P.Block.PosX & 0x3FFFFFFLL) << 38 | ((int64)P.Block.PosY & 0xFFFLL) | ((int64)P.Block.PosZ & 0x3FFFFFFLL) << 12);
		W.WriteByte(bCtrl ? 1 : 0); // BOOL includeData (ServerboundPickItemFromBlockPacket.java:14)
	}
	else return; // hitResult MISS (:2542) — nothing sent
	// SendPlayPacket (MCConnection.h:68) writes the id varint, then SendFramed — same wire bytes as before.
	Conn->SendPlayPacket(PacketId, W.Data);
}

void AMCUnrealPlayerController::McSwing()
{
	const FMCItemUse U = FMCItemUse::OfSlot(MCHandItem(0));
	GMCHand.Swing(0, U.AttackSwing, U.AttackTicks); Connection->SendPunch();
}

bool MCAct_WithinBorder(int32 X, int32 Y, int32 Z) { return MCPActWithinBorder(X, Y, Z); }
int32 MCAct_LookedAtEntity(const UMCConnection& C, const FVector& Eye, const FVector& Dir) { return Pick(C, Eye, Dir).Eid; }

void AMCUnrealPlayerController::McSetBlockLocal(int32 X, int32 Y, int32 Z, uint32 State) // ClientLevel.setBlock while predicting (:233-245)
{
	const uint32 Known = Connection->GetBlockStateAt(X, Y, Z); if (Known == State) return;
	Connection->RetainKnownServerState(FIntVector(X, Y, Z), Known);
	if (UMCWorldManager* WM = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr) WM->SetBlockState(X, Y, Z, State, true);
}

// MultiPlayerGameMode.destroyBlock (MultiPlayerGameMode.java:131-134): a GameMasterBlock is only destroyable
// when the player has canUseGameMasterBlocks (permission >= 2, MCConnection.h:207). Implementers (m264):
// CommandBlock.java:31 — repeating and chain command blocks are CommandBlock too (Blocks.java:3544-3553) —
// JigsawBlock.java:23, StructureBlock.java:25, TestBlock.java:27, TestInstanceBlock.java:14.
static bool GMCIsGameMasterBlockState(uint32 State)
{
	const FMCBlockState* BS = GMCBlockRegistry.GetState(State);
	if (!BS) return false;
	const FString& N = BS->Name;
	return N == TEXT("command_block") || N == TEXT("repeating_command_block") || N == TEXT("chain_command_block")
		|| N == TEXT("structure_block") || N == TEXT("jigsaw") || N == TEXT("test_block") || N == TEXT("test_instance_block");
}

// MultiPlayerGameMode.destroyBlock: predicted removal (leaving the block's own water), break sound.
void AMCUnrealPlayerController::McDestroyBlock(int32 X, int32 Y, int32 Z)
{
	const uint32 Old = Connection->GetBlockStateAt(X, Y, Z);
	if (Old == 0) return;
	if (!HeldCanDestroy(Connection->IsInstabuild())) return; // MultiPlayerGameMode.java:127-129
	if (!Connection->IsGameMaster() && GMCIsGameMasterBlockState(Old)) return; // MultiPlayerGameMode.java:132-134
	static const uint32 WaterState = []
	{
		for (uint32 i = 0; i < 40000; ++i) { const FMCPhysState& S = FMCPhysicsData::Get().State(i); if (S.Special == MCSP_WATER_BLOCK && S.Amount == 8 && !S.Falling) return i; }
		return 0u;
	}();
	const FMCPhysState& S = FMCPhysicsData::Get().State(Old); const FMCBlockState* OldB = GMCBlockRegistry.GetState(Old);
	const bool bLiquidBlock = OldB && (OldB->Name == TEXT("water") || OldB->Name == TEXT("lava")); // its fluid's legacy block is the block itself
	McSetBlockLocal(X, Y, Z, bLiquidBlock ? Old : S.Fluid == 1 ? WaterState : 0u); // :141-142 fluidState.createLegacyBlock(): a waterlogged block, a water plant or a bubble column leaves a water source
	MCSoundManager::OnLevelEvent(2001, (int32)Old, X, Y, Z, false, Old);
}

void AMCUnrealPlayerController::McStopDestroy() // stopDestroyBlock
{
	if (!Act.bDestroying) return;
	Connection->SendPlayerAction(MC264::PA_ABORT_DESTROY_BLOCK, Act.X, Act.Y, Act.Z, MC264::DIR_DOWN, 0);
	Act.bDestroying = false; Act.Progress = 0.0f;
	GMCHand.ResetAttackStrength();
}

void AMCUnrealPlayerController::McStartDestroy(int32 X, int32 Y, int32 Z, int32 Dir) // startDestroyBlock
{
	const bool bSame = X == Act.X && Y == Act.Y && Z == Act.Z && HeldItem() == Act.DestroyItem;
	// MultiPlayerGameMode.startDestroyBlock :155-157: adventure mode gates the break on the main hand's
	// can_break component (Player.blockActionRestricted, Player.java:195-210).
	if (Connection->JoinGameGameType == MC264::GT_ADVENTURE && MCPActAdventureRestricted(MCHandItem(0), Connection->GetBlockStateAt(X, Y, Z))) return;
	if (!MCPActWithinBorder(X, Y, Z)) return; // :159-161: world border (WorldBorder.isWithinBounds)
	if (Connection->IsInstabuild())
	{
		const int32 Seq = Connection->BeginPredictedAction();
		McDestroyBlock(X, Y, Z);
		Connection->SendPlayerAction(MC264::PA_START_DESTROY_BLOCK, X, Y, Z, (uint8)Dir, Seq);
		Act.DestroyDelay = 5;
	}
	else if (!Act.bDestroying || !bSame)
	{
		if (Act.bDestroying) Connection->SendPlayerAction(MC264::PA_ABORT_DESTROY_BLOCK, Act.X, Act.Y, Act.Z, (uint8)Dir, 0);
		const uint32 State = Connection->GetBlockStateAt(X, Y, Z);
		const int32 Seq = Connection->BeginPredictedAction();
		if (const FMCBlockState* AB = GMCBlockRegistry.GetState(State)) if (AB->Name.EndsWith(TEXT("redstone_ore"))) MCAmbientParticles::BlockUse(X, Y, Z, State); // RedStoneOreBlock.attack
		if (State != 0 && FMCGameplayData::Get().DestroyProgress(State, HeldItem(), HeldComps()) >= 1.0f) McDestroyBlock(X, Y, Z);
		else
		{
			Act.bDestroying = true; Act.X = X; Act.Y = Y; Act.Z = Z; Act.Direction = Dir; Act.DestroyItem = HeldItem(); Act.Progress = 0.0f;
			// ClientLevel.addBreakingBlockEffects (ClientLevel.java:1095-1106), called when the break starts
			// (MultiPlayerGameMode.java:205): the block's hit sound and break particles.
			if (State != 0)
			{
				if (const FMCBlockSounds& BS = MCBlockSound_Set(State); !BS.Hit.IsEmpty()) MCSoundManager::Play(BS.Hit, EMCSoundSource::Blocks, FVector(X + 0.5, Y + 0.5, Z + 0.5), (BS.Volume + 1.0f) / 8.0f, BS.Pitch * 0.5f); // playBreakingSound (ClientLevel.java:1144-1161): volume (v + 1) / 8, pitch * 0.5
				MCParticles::HitBlock(FIntVector(X, Y, Z), Dir, State); // addBreakingParticles (:1108-1142); air/invisible/terrain checks inside (MCParticles.cpp:404)
			}
		}
		Connection->SendPlayerAction(MC264::PA_START_DESTROY_BLOCK, X, Y, Z, (uint8)Dir, Seq);
		UE_LOG(LogMCUnreal, Log, TEXT("MINE start (%d,%d,%d) state=%u item=%d perTick=%.5f seq=%d"), X, Y, Z, State, HeldItem(), FMCGameplayData::Get().DestroyProgress(State, HeldItem(), HeldComps()), Seq);
	}
}

bool AMCUnrealPlayerController::McContinueDestroy(int32 X, int32 Y, int32 Z, int32 Dir) // continueDestroyBlock
{
	if (Act.DestroyDelay > 0) { --Act.DestroyDelay; return true; }
	if (Connection->IsInstabuild() && MCPActWithinBorder(X, Y, Z)) { McStartDestroy(X, Y, Z, Dir); return true; } // MultiPlayerGameMode.java :238-250: instabuild && isWithinBounds
	if (!(Act.bDestroying && X == Act.X && Y == Act.Y && Z == Act.Z && HeldItem() == Act.DestroyItem)) { McStartDestroy(X, Y, Z, Dir); return true; }
	const uint32 State = Connection->GetBlockStateAt(X, Y, Z);
	if (State == 0) { Act.bDestroying = false; return false; }
	Act.Progress += FMCGameplayData::Get().DestroyProgress(State, HeldItem(), HeldComps());
	if (Act.Progress >= 1.0f)
	{
		Act.bDestroying = false;
		const int32 Seq = Connection->BeginPredictedAction();
		McDestroyBlock(X, Y, Z);
		Connection->SendPlayerAction(MC264::PA_STOP_DESTROY_BLOCK, X, Y, Z, (uint8)Dir, Seq);
		Act.Progress = 0.0f; Act.DestroyDelay = 5;
		UE_LOG(LogMCUnreal, Log, TEXT("MINE done (%d,%d,%d) seq=%d"), X, Y, Z, Seq);
	}
	else if (Act.Direction != Dir)
	{
		Act.Direction = Dir;
		Connection->SendPlayerAction(MC264::PA_CHANGE_DESTROY_DIRECTION, X, Y, Z, (uint8)Dir, 0);
	}
	return true;
}

// Item.getPlayerPOVHitResult(SOURCE_ONLY): the fluid the look meets before any block, 0 none, 1 water, 2 lava.
static int32 HitsFluidSource(const UMCConnection& C, const FVector& Eye, const FVector& Dir, double Range, FIntVector* OutPos = nullptr) // BlockGetter.clip: cell after cell, the box of a source up to FlowingFluid.getHeight
{
	FMCBlockHit H; if (MCRaycastBlocks(C, Eye, Dir, (float)Range, H)) Range = FVector::Dist(Eye, FVector(H.PosX + H.CursorX, H.PosY + H.CursorY, H.PosZ + H.CursorZ));
	FIntVector P(FMath::FloorToInt32(Eye.X), FMath::FloorToInt32(Eye.Y), FMath::FloorToInt32(Eye.Z)); double Next[3], Step[3]; const FMCPhysicsData& D = FMCPhysicsData::Get();
	for (int32 i = 0; i < 3; ++i) { Step[i] = Dir[i] == 0.0 ? DBL_MAX : 1.0 / FMath::Abs(Dir[i]); Next[i] = Dir[i] == 0.0 ? DBL_MAX : ((Dir[i] > 0.0 ? P[i] + 1.0 : (double)P[i]) - Eye[i]) / Dir[i]; }
	for (double In = 0.0; In < Range;)
	{
		const int32 A = Next[0] < Next[1] ? (Next[0] < Next[2] ? 0 : 2) : (Next[1] < Next[2] ? 1 : 2); const double Out = Next[A];
		const FMCPhysState& S = D.State(C.GetBlockStateAt(P.X, P.Y, P.Z));
		if (S.Fluid && S.Amount == 8 && !S.Falling)
		{
			const double Top = P.Y + (D.State(C.GetBlockStateAt(P.X, P.Y + 1, P.Z)).Fluid == S.Fluid ? 1.0 : 8.0 / 9.0), Y0 = Eye.Y + Dir.Y * In, Y1 = Eye.Y + Dir.Y * Out;
			if ((Y0 < Top || Y1 < Top) && (Y0 < Top || Eye.Y + Dir.Y * Range < Top)) { if (OutPos) *OutPos = P; return S.Fluid; }
		}
		In = Out; Next[A] += Step[A]; P[A] += Dir[A] > 0.0 ? 1 : -1;
	}
	return 0;
}

static FIntVector FaceOf(int32 Face) { static const FIntVector D[] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; return D[FMath::Clamp(Face, 0, 5)]; }
static const FString& BlockName(uint32 State) { static const FString None; const FMCBlockState* S = GMCBlockRegistry.GetState(State); return S ? S->Name : None; }

// Predicted state id for a transformed block: CopyPropertiesProvider keeps the clicked state's props
// (BlockTransformers.java :95-119) and KeepProps override them; when no state of the target block fits the
// kept props (fire, farmland) the first registered state is the default state (FlintAndSteelItem.java :32-35,
// farmland moisture 0). Best fit wins, ties go to the lowest state id.
static uint32 McPredictState(const FString& Name, const TMap<FString, FString>& Old, const TMap<FString, FString>& Keep)
{
	TMap<FString, FString> C = Old;
	for (const TPair<FString, FString>& K : Keep) C.Add(K.Key, K.Value);
	uint32 First = 0; bool bFirst = false; int32 Best = -1, BestState = 0;
	for (uint32 i = 0; i < (uint32)GMCBlockRegistry.States.Num(); ++i)
	{
		const FMCBlockState& S = GMCBlockRegistry.States[i];
		if (S.Name != Name) continue;
		if (!bFirst) { First = i; bFirst = true; }
		int32 Score = 0; bool bFit = true;
		for (const TPair<FString, FString>& P : S.Props)
		{
			const FString* V = C.Find(P.Key);
			if (!V || *V != P.Value) { bFit = false; break; }
			++Score;
		}
		if (bFit && Score > Best) { Best = Score; BestState = (int32)i; }
	}
	return Best >= 0 ? (uint32)BestState : First;
}

// ---------------------------------------------------------------- Q321: predicted block placement
// MultiPlayerGameMode.useItemOn (c264 :315-327) wraps itemStack.useOn in startPrediction; the
// client-side BlockItem.place (m264 :56-103) writes the block immediately and the server's block
// update / BLOCK_CHANGED_ACK resolve it (BlockStatePredictionHandler.java :38-50). Only placements
// whose state is surely computable are predicted here: blocks whose states carry no props, and
// RotatedPillarBlock axis pillars (axis = the clicked face's axis, RotatedPillarBlock.java :47-49).
// Everything else waits for the server as before. UMCConnection keeps the server's state of every block changed here
// (RetainKnownServerState, EndPredictionsUpTo).

namespace
{
	// Entity.isColliding (Entity.java:336-339): the block's collision shape at P, moved to P, strictly
	// intersects the player's bounding box. The shape mirrors FMCPlayerPhysics::CollisionShape
	// (MCPhysics.cpp:217-234) — BlockState.getCollisionShape with the player's CollisionContext
	// (Entity.java:337 CollisionContext.of(this)); K.bShift is the private keys struct, so the public
	// bCrouching stands in. Cell test as BoatShapeOverlaps (MCBoatSim.cpp:11-24).
	static bool GMCCollidesWithBlockState(uint32 State, const FIntVector& P, const FBox3d& B)
	{
		const FMCPhysicsData& D = FMCPhysicsData::Get();
		const FMCPhysState& S = D.State(State);
		FVector Off = FVector(P.X, P.Y, P.Z);
		const FMCVoxelShape* Sh = &D.Shape(S.Collision);
		switch (S.Special)
		{
		case MCSP_SCAFFOLDING: case MCSP_SCAFFOLDING_BOTTOM: // ScaffoldingBlock.java:138-146
			if (GMCPlayer.Pos.Y > P.Y + 1.0 - (double)1.0e-5f && !GMCPlayer.bCrouching) Sh = &D.ScaffoldStable;
			else Sh = S.Special == MCSP_SCAFFOLDING_BOTTOM && GMCPlayer.Pos.Y > P.Y - (double)1.0e-5f ? &D.ScaffoldUnstableBottom : &D.Empty;
			break;
		case MCSP_POWDER_SNOW: // PowderSnowBlock.java:116-132
			if (GMCPlayer.FallDistance > 2.5) Sh = &D.PowderSnowFalling;
			else Sh = GMCPlayer.bLeatherBoots && GMCPlayer.Pos.Y > P.Y + 1.0 - (double)1.0e-5f && !GMCPlayer.bCrouching ? &D.Cube : &D.Empty;
			break;
		default:
			if (S.Has(MCPHYS_COLLISION_OFFSET)) Off += FMCPhysicsData::ShapeOffset(S, P.X, P.Z);
			break;
		}
		if (Sh->IsEmpty()) return false;
		const int32 NX = Sh->C[0].Num() - 1, NY = Sh->C[1].Num() - 1, NZ = Sh->C[2].Num() - 1;
		for (int32 I = 0; I < NX * NY * NZ; ++I)
		{
			if (!((Sh->Bits[I >> 3] >> (I & 7)) & 1)) continue;
			const int32 CX = I / (NY * NZ), CY = (I / NZ) % NY, CZ = I % NZ;
			const double X0 = Off.X + Sh->C[0][CX], X1 = Off.X + Sh->C[0][CX + 1];
			const double Y0 = Off.Y + Sh->C[1][CY], Y1 = Off.Y + Sh->C[1][CY + 1];
			const double Z0 = Off.Z + Sh->C[2][CZ], Z1 = Off.Z + Sh->C[2][CZ + 1];
			if (X0 < B.Max.X && B.Min.X < X1 && Y0 < B.Max.Y && B.Min.Y < Y1 && Z0 < B.Max.Z && B.Min.Z < Z1) return true;
		}
		return false;
	}

}

// The rest of BlockItem.place (:94-101) after the blocks are set: the sound, one item less, and the empty bucket of SolidBucketItem.useOn (:27-35). True when the hand dips (Minecraft.startUseItem :1869-1873).
static bool MCPAct_Placed(const FMCPlaced& P, const FString& Item, int32 Hand, bool bInstabuild)
{
	const bool bBucket = Item == TEXT("powder_snow_bucket"); MCSoundManager::ExpectPlacement(P.Pos, 1, bBucket ? FString(TEXT("item.bucket.empty_powder_snow")) : FString()); MCSoundManager::OnBlockUpdate(P.Pos.X, P.Pos.Y, P.Pos.Z, P.State - 1, P.State); // plays now; the server's update finds nothing left to play
	if (bInstabuild) return true; FMCHudState::FSlot& Slot = GMCHudState.Inventory[Hand == 1 ? 45 : 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; if (Slot.Count > 0) --Slot.Count;
	if (bBucket) { Slot = FMCHudState::FSlot(); Slot.ItemId = MCItemModels::IdOf(TEXT("bucket")); Slot.Count = 1; return false; } return Slot.Count > 0;
}

// EnchantmentHelper.getTridentSpinAttackStrength: TRIDENT_SPIN_ATTACK_STRENGTH = perLevel(1.5F, 0.75F) (Enchantments.java:841), 0 without riptide.
static float MCPAct_SpinStrength(const FMCHudState::FSlot& S)
{
	float Strength = 0.0f; FMCItemValues V; // modifyTridentSpinAttackStrength over the enchantments
	V.Read(S, [](const FNbtTag&) { return FMCRichText(); }); // enchantments only; the Component text is irrelevant here
	for (const FMCItemValues::FEnchantment& E : V.Enchants)
	{
		FString N = MCEntity_RegistryName(TEXT("minecraft:enchantment"), E.Id).Replace(TEXT("minecraft:"), TEXT("")); // registry name first (MCItemTooltip.cpp:200-205 pattern)
		if (N.IsEmpty() && E.Id == 32) N = TEXT("riptide"); // wire-order fallback: MCIT_EnchantNames[32] = riptide (MCItemTooltip.cpp:189)
		if (const FNbtTag* D = MCReg_At(TEXT("enchantment"), E.Id)) Strength = MCReg_ValueEffect(MCReg_Get(D, TEXT("effects.minecraft:trident_spin_attack_strength")), E.Level, Strength);
		else if (N == TEXT("riptide") && E.Level > 0) Strength += 1.5f + 0.75f * (E.Level - 1);
	}
	return Strength;
}
static bool MCPAct_InWaterOrRain() // Entity.isInWaterOrRain (Entity.java:1641-1648) of the own player
{
	const int32 BX = FMath::FloorToInt32(GMCPlayer.Pos.X), BY = FMath::FloorToInt32(GMCPlayer.Pos.Y), BZ = FMath::FloorToInt32(GMCPlayer.Pos.Z);
	return GMCPlayer.bInWater || AMCWeatherActor::RainsAt(BX, BY, BZ) || AMCWeatherActor::RainsAt(BX, FMath::FloorToInt32(GMCPlayer.Bounds().Max.Y), BZ);
}
static FMCHudState::FSlot& MCPAct_HandSlot(int32 Hand) { return GMCHudState.Inventory[Hand ? 45 : 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; }
static void MCPAct_Consume(int32 Hand, bool bInf) { FMCHudState::FSlot& Held = MCPAct_HandSlot(Hand); if (!bInf && Held.Count > 0 && --Held.Count <= 0) Held.ItemId = -1; } // ItemStack.consume(1, player)

// useOn of the items that are neither tools nor blocks. 0 PASS, 1 SUCCESS (swing), -1 FAIL. OutState: what the clicked block becomes, 0 nothing.
static int32 MCPAct_UseOnOther(UMCConnection& C, const FString& Item, int32 Hand, const FMCBlockHit& H, const FString& Block, uint32& OutState)
{
	const FMCHudState::FSlot& S = MCHandItem(Hand); const bool bInf = C.IsInstabuild(); const uint32 Clicked = C.GetBlockStateAt(H.PosX, H.PosY, H.PosZ);
	if (Item == TEXT("end_crystal")) // EndCrystalItem.java:23-57
	{
		if ((Block != TEXT("obsidian") && Block != TEXT("bedrock")) || !MCBlockRules::Air(C.GetBlockStateAt(H.PosX, H.PosY + 1, H.PosZ))) return -1;
		const FBox3d Room(FVector(H.PosX, H.PosY + 1.0, H.PosZ), FVector(H.PosX + 1.0, H.PosY + 3.0, H.PosZ + 1.0));
		const auto Meets = [&Room](const FBox3d& B) { return B.Min.X < Room.Max.X && B.Max.X > Room.Min.X && B.Min.Y < Room.Max.Y && B.Max.Y > Room.Min.Y && B.Min.Z < Room.Max.Z && B.Max.Z > Room.Min.Z; };
		if (!GMCPlayer.bSpectator && Meets(GMCPlayer.Bounds())) return -1;
		for (const auto& KV : C.EntityStore.Entities)
		{
			const FVector P = KV.Value.GetRenderPos(); if (FVector::DistSquared(P, Room.GetCenter()) > 4096.0) continue; const FVector2f Box = MCEntity_Box(KV.Value);
			if (Meets(FBox3d(FVector(P.X - Box.X * 0.5, P.Y, P.Z - Box.X * 0.5), FVector(P.X + Box.X * 0.5, P.Y + Box.Y, P.Z + Box.X * 0.5)))) return -1;
		}
		MCPAct_Consume(Hand, bInf); return 1; // shrink(1); creative gets the count back (MultiPlayerGameMode.java:360-363)
	}
	if (Item == TEXT("potion")) // PotionItem.java:35-61: water on earth makes mud; the splash and the sounds are the server's
	{
		const FString Name = MCEntity_RegistryName(TEXT("minecraft:potion"), S.Ext.PotionId);
		if (H.Face == 0 || S.Ext.PotionId < 0 || !(Name.IsEmpty() ? S.Ext.PotionId == 0 : Name == TEXT("minecraft:water")) || !MCBlockRules::HasTag(Clicked, TEXT("convertible_to_mud"))) return 0;
		MCPAct_Consume(Hand, bInf); OutState = McPredictState(TEXT("mud"), TMap<FString, FString>(), TMap<FString, FString>()); return 1;
	}
	if (Item == TEXT("compass") && Block == TEXT("lodestone")) // CompassItem.java:48-70; the sound is the server's
	{
		const auto Lock = [&](FMCHudState::FSlot& Sl) { Sl.Ext.bLodestone = Sl.Ext.bLodestoneTarget = true; Sl.Ext.LodestoneDim = C.JoinGameSpawnDimension; Sl.Ext.Lodestone = FIntVector(H.PosX, H.PosY, H.PosZ); };
		if (!bInf && S.Count == 1) { Lock(MCPAct_HandSlot(Hand)); return 1; }
		FMCHudState::FSlot New = S; New.Count = 1; Lock(New); MCPAct_Consume(Hand, bInf);
		for (int32 i = 0; i < 36; ++i) if (FMCHudState::FSlot& To = GMCHudState.Inventory[i < 9 ? 36 + i : i]; To.Count <= 0 || To.ItemId <= 0) { To = New; break; } // Inventory.getFreeSlot: the hotbar first
		return 1;
	}
	if (Item.EndsWith(TEXT("_cushion"))) // CushionItem.java:33-72; the entity, its sound and the smaller stack are the server's
	{
		return MCBlockRules::CushionPlaces(MCBlockRules::World(C, nullptr), GMCPlayer.Pos + FVector(0, GMCPlayer.EyeHeight(), 0), FIntVector(H.PosX, H.PosY, H.PosZ), H.Face, FVector(H.PosX + H.CursorX, H.PosY + H.CursorY, H.PosZ + H.CursorZ)) ? 1 : -1;
	}
	switch (MCEntityPlace_UseOn(C, Item, H))
	{
	case EMCEntityPlace::Stop: return -1;
	case EMCEntityPlace::SuccessShrink: MCPAct_Consume(Hand, bInf); return 1;
	case EMCEntityPlace::Success: return 1;
	default: return 0;
	}
}

bool MCAct_CollidesWithState(uint32 State, const FIntVector& P, const FBox3d& B) { return GMCCollidesWithBlockState(State, P, B); }

static void MCPAct_Cooldown(const FMCHudState::FSlot& S, int32 Ticks) { if (Ticks > 0) GMCHud.Cooldowns.AddCooldown(MCItemCooldownGroup(TEXT("minecraft:") + MCItemModels::NameOf(S.ItemId), MCPActScan(S.Ext.Patch).CooldownGroup), Ticks); } // ItemCooldowns.addCooldown(stack, ticks)
void MCAct_AfterUse(const FMCHudState::FSlot& Before) // ItemStack.applyAfterUseComponentSideEffects (:405-419) on the client: the cooldown runs from the click on, not from the server's answer. The remainder comes from the server
{
	if (Before.ItemId <= 0) return; const FMCPActComps C = MCPActScan(Before.Ext.Patch); const FString& N = MCItemModels::NameOf(Before.ItemId);
	const float Secs = C.bHasCooldown ? C.CooldownSeconds : Before.Ext.Pack && Before.Ext.Pack->Gone.Contains(TEXT("use_cooldown")) ? 0.0f : N == TEXT("ender_pearl") || N == TEXT("chorus_fruit") ? 1.0f : N == TEXT("wind_charge") ? 0.5f : 0.0f; // Items.java:2075, 2201, 2369
	MCPAct_Cooldown(Before, (int32)(Secs * 20.0f));
}

int32 AMCUnrealPlayerController::McUseItem(int32 Hand, const FVector& Eye, const FVector& Dir) // MultiPlayerGameMode.useItem
{
	const FMCHudState::FSlot& S = MCHandItem(Hand); if (S.ItemId <= 0) return USE_PASS;
	const FString& N = MCItemModels::NameOf(S.ItemId); const FMCItemUse U = FMCItemUse::OfSlot(S); const bool bInf = Connection->IsInstabuild();
	const int32 UseSeq = Connection->BeginPredictedAction(); // startPrediction sequence (MultiPlayerGameMode.java :387), carried into the predicted fluid placement below
	Connection->SendUseItem((uint8)Hand, UseSeq, McYaw, McPitch);
	// MultiPlayerGameMode.useItem :390-393: a hand on cooldown — the packet above still goes out, the
	// client result is PASS (itemStack.use is skipped).
	const FMCPActComps UC = MCPActScan(S.Ext.Patch); // Q496: one scan feeds the cooldown check and the equip/consume branches below
	if (MCPActOnCooldown(S, UC.CooldownGroup)) return USE_PASS; // every item can be on cooldown: a pearl by its own component, a shield by an axe
	auto Start = [&](int32 Result) { GMCHand.StartUse(Hand); return Result; };
	auto HasArrow = [&] { for (const FMCHudState::FSlot& A : GMCHudState.Inventory) if (A.Count > 0 && MCItemModels::NameOf(A.ItemId).EndsWith(TEXT("arrow"))) return true; return bInf; };
	FMCBlockHit H; auto HitsBlock = [&] { return MCRaycastBlocks(*Connection, Eye, Dir, (float)GMCPlayer.AttrBlockRange, H); };
	// ItemUtils.createFilledResult (ItemUtils.java :17-37), the client half of heldItemTransformedTo
	// (MultiPlayerGameMode.java :366-371 useOn, :396-405 use): the result stack replaces the held one or joins
	// the inventory; creative keeps the held stack when the inventory already has the result (:21-23).
	auto FillResult = [&](const TCHAR* ResultName, bool bPotion)
	{
		FMCHudState::FSlot& Held = GMCHudState.Inventory[Hand ? 45 : 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; // MCHandItem slot math (MCHand.cpp :49)
		auto Put = [&](FMCHudState::FSlot& Dst) { Dst.ItemId = MCItemModels::IdOf(ResultName); Dst.Count = 1; Dst.Damage = 0; Dst.MaxDamage = 0; Dst.CustomName.Reset(); Dst.Ext = FMCHudState::FItemExtra(); if (bPotion) { Dst.Ext.bHasPotion = true; Dst.Ext.PotionId = 0; Dst.Ext.PotionColor = -1; } }; // water potion: id 0 (PotionIds.java:8 via GMCreative_PotionId, MCCreativeStacks.cpp :138-143), no effects so no tint (MCItemTooltip.cpp :1271)
		if (bInf) // :21-23 creative: add the result when the inventory lacks it, the held stack stays as it is
		{
			const int32 ResId = MCItemModels::IdOf(ResultName);
			for (const FMCHudState::FSlot& A : GMCHudState.Inventory) if (A.ItemId == ResId && A.Count > 0) return;
			for (FMCHudState::FSlot& A : GMCHudState.Inventory) if (A.ItemId <= 0 || A.Count <= 0) { Put(A); return; } // full inventory: the result is dropped (:31-33)
			return;
		}
		if (Held.Count > 1) { --Held.Count; for (FMCHudState::FSlot& A : GMCHudState.Inventory) if (A.ItemId <= 0 || A.Count <= 0) { Put(A); return; } } // :26 consume(1), :31-33 the result joins the inventory
		else Put(Held); // :27-28 the stack becomes empty -> the held slot becomes the result
	};
	switch (U.Use)
	{
	case FMCItemUse::Eat: case FMCItemUse::Drink:
	{
		const FMCItemInfo& I = FMCGameplayData::Get().Item(S.ItemId);
		if (!(I.Flags & FMCItemInfo::Food) || (I.Flags & FMCItemInfo::AlwaysEdible) || GMCHudState.Food < 20 || bInf) // Player.canEat (Consumable.java :96-99)
		{
			const int32 Ticks = UC.bHasConsumable ? (int32)(UC.ConsumeSeconds * 20.0f) : U.UseTicks; // Consumable.consumeTicks :101-103; the dump holds the item default
			if (Ticks > 0) return Start(USE_CONSUME); // :67-70 consumesOverTime
			// :71-73 consumeTicks 0: onConsume (:78-94) runs at once on the client, CONSUME.heldItemTransformedTo(result)
			if (UC.bConsumeParticles) MCParticleHooks::OwnItemParticles(S.ItemId, 16); // :106-108 spawnItemParticles(item, 16)
			const bool bDrink = U.Use == FMCItemUse::Drink;
			const FString Snd = UC.bConsumeSound ? UC.ConsumeSoundName : !bDrink ? TEXT("minecraft:entity.generic.eat") : N == TEXT("honey_bottle") ? TEXT("minecraft:item.honey_bottle.drink") : TEXT("minecraft:entity.generic.drink"); // getConsumingSound :125-128, builder default GENERIC_EAT (:144)
			MCSoundManager::OnServerSound(Snd, 7, GMCPlayer.Pos.X, GMCPlayer.Pos.Y, GMCPlayer.Pos.Z,
				bDrink ? 0.5f : FMath::RandBool() ? 0.5f : 1.0f, bDrink ? FMath::FRandRange(0.9f, 1.0f) : 1.0f + 0.2f * (FMath::FRand() - FMath::FRand()), FMath::Rand()); // :110-122 volume/pitch per animation, as FMCHand::ConsumeSound (MCHand.cpp :121-122)
			if (!bInf && S.Count > 0) { FMCHudState::FSlot& Held = GMCHudState.Inventory[Hand ? 45 : 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; if (--Held.Count <= 0) Held.ItemId = -1; } // :92, ItemStack.java
			return USE_CONSUME; // :73 CONSUME.heldItemTransformedTo(result), the hand already holds the shrunk stack
		}
		return USE_FAIL; // :64-65 canConsume false
	}
	case FMCItemUse::Bow: return HasArrow() ? Start(USE_CONSUME) : USE_FAIL;
	case FMCItemUse::Crossbow: return S.Ext.Charged ? USE_CONSUME : HasArrow() || MCHandItem(1).ItemId == MCItemModels::IdOf(TEXT("firework_rocket")) ? Start(USE_CONSUME) : USE_FAIL;
	case FMCItemUse::Trident: return S.MaxDamage > 0 && S.Damage >= S.MaxDamage - 1 || (MCPAct_SpinStrength(S) > 0.0f && !MCPAct_InWaterOrRain()) ? USE_FAIL : Start(USE_CONSUME); // TridentItem.java:122-130
	case FMCItemUse::TootHorn: // InstrumentItem.use:30-52: startUsingItem then play(); the 140-tick cooldown (InstrumentItem.java:42-45 floor(7.0*20), Instruments.java:16) arrives with the server's ClientboundCooldownPacket
	{
		// play() (:70-75) runs in the client-predicted use here; level.playSound(player, player, ...) has except = owner, so the server
		// chunk broadcast (ClientboundSoundPacket carries no listener) skips the owner - no second sound for the player who tooted.
		// Instrument -1: the stack carries none of its own, so it is the item type's default, ponder (Items.java GOAT_HORN)
		static const TCHAR* Horns[] = { TEXT("ponder"), TEXT("sing"), TEXT("seek"), TEXT("feel"), TEXT("admire"), TEXT("call"), TEXT("yearn"), TEXT("dream") }; // Instruments.java:32-39; the server decides the registry order, so go by name
		const FString InstName = MCEntity_RegistryName(TEXT("minecraft:instrument"), S.Ext.Instrument); int32 Inst = 0; for (int32 h = 0; h < 8; ++h) if (InstName.Contains(FString(Horns[h]) + TEXT("_goat_horn"))) Inst = h;
		if (const FNbtTag* D = MCReg_At(TEXT("instrument"), S.Ext.Instrument)) { MCSoundManager::Play(MCReg_Sound(D, TEXT("sound_event")), EMCSoundSource::Records, GMCPlayer.Pos, (float)MCReg_Num(D, TEXT("range"), 256.0) / 16.0f, 1.0f); const int32 Rn = Start(USE_CONSUME); MCPAct_Cooldown(S, FMath::FloorToInt32((float)MCReg_Num(D, TEXT("use_duration"), 7.0) * 20.0f)); return Rn; } // an instrument of a data pack
		MCSoundManager::Play(FString::Printf(TEXT("item.goat_horn.sound.%d"), Inst), EMCSoundSource::Records, GMCPlayer.Pos, 16.0f, 1.0f); // :71-73 volume = range/16 = 256/16 (Instruments.java:15), pitch 1.0, SoundSource.RECORDS
		MCPAct_Cooldown(S, 140); return Start(USE_CONSUME); // addCooldown (:42-45), on both sides
	}
	case FMCItemUse::Spyglass: MCSoundManager::PlayPlayer(TEXT("item.spyglass.use")); return Start(USE_CONSUME); // SpyglassItem.java:31
	case FMCItemUse::Spear: // Item.java:216-219 kineticWeapon.makeSound(player), the wooden one has its own sound (Item.java:540)
		MCSoundManager::PlayPlayer(N == TEXT("wooden_spear") ? TEXT("item.spear_wood.use") : TEXT("item.spear.use")); return Start(USE_CONSUME);
	case FMCItemUse::Block: return Start(USE_CONSUME);
	case FMCItemUse::Bundle: return Start(USE_SUCCESS);
	default: break;
	}
	static const TSet<FString> Thrown = { TEXT("egg"), TEXT("blue_egg"), TEXT("brown_egg"), TEXT("snowball"), TEXT("ice_ball"), TEXT("ender_pearl"), TEXT("experience_bottle"), TEXT("splash_potion"), TEXT("lingering_potion"), TEXT("wind_charge"),
		TEXT("fishing_rod"), TEXT("writable_book"), TEXT("written_book"), TEXT("knowledge_book"), TEXT("map"), TEXT("elytra") };
	if (N == TEXT("writable_book")) GMCHud.OpenBookEdit(Hand); // WritableBookItem.use -> LocalPlayer.openItemGui
	if (N == TEXT("elytra") || N.EndsWith(TEXT("_helmet")) || N.EndsWith(TEXT("_chestplate")) || N.EndsWith(TEXT("_leggings")) || N.EndsWith(TEXT("_boots")) || N.EndsWith(TEXT("_skull")) || N.EndsWith(TEXT("_head")) || N == TEXT("carved_pumpkin")) return MCPActEquipmentUse(N, UC, Hand, bInf); // Q496: Item.use :209-211 runs the swap on the client too (shield: BLOCKS_ATTACKS -> the Block case above)
	static const TSet<FString> Spent = { TEXT("egg"), TEXT("blue_egg"), TEXT("brown_egg"), TEXT("snowball"), TEXT("ice_ball"), TEXT("ender_pearl"), TEXT("experience_bottle"), TEXT("splash_potion"), TEXT("lingering_potion"), TEXT("wind_charge") };
	if (Spent.Contains(N)) MCPAct_Consume(Hand, bInf); // SnowballItem.java:41 and the others: consume(1, player) on both sides
	if (Thrown.Contains(N)) return USE_SUCCESS;
	if (N == TEXT("ender_eye")) return USE_SERVER;
	if (N == TEXT("firework_rocket")) return GMCPlayer.bFallFlying ? USE_SUCCESS : USE_PASS;
	if (N == TEXT("bucket")) // BucketItem.use, the empty one: BucketPickup.getPickupSound
	{
		FIntVector At; const int32 F = HitsFluidSource(*Connection, Eye, Dir, GMCPlayer.AttrBlockRange, &At); const bool bBlock = !F && HitsBlock(); if (bBlock) At = FIntVector(H.PosX, H.PosY, H.PosZ); const uint32 State = F || bBlock ? Connection->GetBlockStateAt(At.X, At.Y, At.Z) : 0;
		const FMCBlockState* B = GMCBlockRegistry.GetState(State); const bool bSnow = B && B->Name == TEXT("powder_snow"), bWet = B && B->Props.FindRef(TEXT("waterlogged")) == TEXT("true"), bFluid = B && (B->Name == TEXT("water") || B->Name == TEXT("lava") || B->Name == TEXT("bubble_column"));
		if ((F || bBlock) && Connection->JoinGameGameType == MC264::GT_ADVENTURE && MCPActAdventureRestricted(S, State, true)) return USE_FAIL; // :56 mayUseItemAt (Player.java:1593-1601): the clicked block must be in can_place_on
		if (bWet && B->Name == TEXT("barrier") && !bInf) return USE_FAIL; // BarrierBlock.pickupBlock (:86-88): only in creative
		if (bSnow || bWet || (F && bFluid)) // BucketPickup: LiquidBlock, BubbleColumnBlock, PowderSnowBlock, SimpleWaterloggedBlock; kelp and seagrass are none
		{
			MCSoundManager::PlayPlayer(bSnow ? TEXT("item.bucket.fill_powder_snow") : F == 2 ? TEXT("item.bucket.fill_lava") : TEXT("item.bucket.fill")); // :77 getPickupSound
			FillResult(bSnow ? TEXT("powder_snow_bucket") : F == 2 ? TEXT("lava_bucket") : TEXT("water_bucket"), false); // :79 createFilledResult(itemStack, taken), :84 SUCCESS.heldItemTransformedTo(result)
			McSetBlockLocal(At.X, At.Y, At.Z, bWet ? McPredictState(B->Name, B->Props, TMap<FString, FString>{ { TEXT("waterlogged"), TEXT("false") } }) : 0u);
			if (bWet && !MCBlockRules::Survives(MCBlockRules::World(*Connection, nullptr), State, At)) McDestroyBlock(At.X, At.Y, At.Z); // SimpleWaterloggedBlock.pickupBlock :43-45
			return USE_SUCCESS;
		}
		if (F) return USE_FAIL;
		return bBlock ? USE_FAIL : USE_PASS;
	}
	if (N == TEXT("glass_bottle"))
	{
		if (HitsFluidSource(*Connection, Eye, Dir, GMCPlayer.AttrBlockRange) != 1) return USE_PASS; // BottleItem.use :55-58: a water fluid source at the hit pos
		MCSoundManager::Play(TEXT("item.bottle.fill"), EMCSoundSource::Neutral, GMCPlayer.Pos); // :59 playGlassBottleFillSound: BOTTLE_FILL, NEUTRAL at the player (:74-76)
		FillResult(TEXT("potion"), true); // :61-62 SUCCESS.heldItemTransformedTo(turnBottleIntoItem(...)): a water potion via ItemUtils.createFilledResult
		return USE_SUCCESS;
	}
	if (MCPlace_OnFluid(N)) // PlaceOnFluidBlockItem.use (:27-46): one block above what the look meets, fluid sources too
	{
		FIntVector At; const bool bFluid = HitsFluidSource(*Connection, Eye, Dir, GMCPlayer.AttrBlockRange, &At) != 0; if (!bFluid && !HitsBlock()) return USE_PASS;
		if (bFluid) { H.PosX = At.X; H.PosY = At.Y; H.PosZ = At.Z; H.Face = 1; H.CursorX = H.CursorZ = 0.5f; H.CursorY = 1.0f; H.bInside = false; } ++H.PosY;
		FMCPlaced Placed; if (!MCPlace_Predict(*Connection, GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr, H, N, Hand, Placed)) return USE_FAIL;
		for (const FMCPlaced::FChange& C : Placed.Blocks) McSetBlockLocal(C.Pos.X, C.Pos.Y, C.Pos.Z, C.State); MCPAct_Placed(Placed, N, Hand, bInf); return USE_SUCCESS;
	}
	if (N.EndsWith(TEXT("_boat")) || N.EndsWith(TEXT("_raft"))) return HitsBlock() || HitsFluidSource(*Connection, Eye, Dir, GMCPlayer.AttrBlockRange) ? USE_SUCCESS : USE_PASS;
	if (N.EndsWith(TEXT("_bucket")) && N != TEXT("milk_bucket") && N != TEXT("powder_snow_bucket"))
	{
		if (!HitsBlock()) return USE_PASS; // BucketItem.use :47-53: MISS / non-block -> PASS
		const uint32 ClickedId = Connection->GetBlockStateAt(H.PosX, H.PosY, H.PosZ);
		if (Connection->JoinGameGameType == MC264::GT_ADVENTURE && MCPActAdventureRestricted(S, ClickedId, true)) return USE_FAIL; // :56 mayUseItemAt
		const bool bNoFluid = N == TEXT("sulfur_cube_bucket"), bLava = N == TEXT("lava_bucket"), bWaterContent = !bLava && !bNoFluid; // content: Fluids.EMPTY (MobBucketItem.java :61-68), LAVA, WATER
		const auto Holder = [bInf](uint32 Id) { const FMCBlockState* B = GMCBlockRegistry.GetState(Id); return !B ? 0 : B->Name == TEXT("kelp") || B->Name == TEXT("kelp_plant") || B->Name == TEXT("seagrass") || B->Name == TEXT("tall_seagrass") ? 1 : !B->Props.Contains(TEXT("waterlogged")) ? 0 : B->Props.FindRef(TEXT("type")) == TEXT("double") || (B->Name == TEXT("barrier") && !bInf) ? 1 : 2; }; // LiquidBlockContainer: 1 = takes nothing (canPlaceLiquid false: water plants, SlabBlock :103-107, BarrierBlock :91-95), 2 = SimpleWaterloggedBlock, takes water
		const FIntVector Beside = FIntVector(H.PosX, H.PosY, H.PosZ) + FaceOf(H.Face); // :60 pos.relative(direction)
		const auto Fits = [&](const FIntVector& At, bool bHit) // emptyContents :111-119
		{
			const uint32 Id = Connection->GetBlockStateAt(At.X, At.Y, At.Z);
			return bNoFluid || MCBlockRules::Air(Id) || ((MCAmbientParticles::IsReplaceable(Id) || !MCBlockRules::Solid(Id) || (bWaterContent && Holder(Id) == 2)) && (!GMCPlayer.bCrouching || !bHit)); // canBeReplaced(fluid), BlockBehaviour.java :264-266
		};
		FIntVector PlacePos = bWaterContent && Holder(ClickedId) ? FIntVector(H.PosX, H.PosY, H.PosZ) : Beside; // :62-63
		if (!Fits(PlacePos, true)) { PlacePos = Beside; if (!Fits(PlacePos, false)) return USE_FAIL; } // :152-153: once more beside the clicked face, without the sneaking rule
		if (const FMCEnvironment& Env = FMCEnvironment::Get(); !bNoFluid && (PlacePos.Y < Env.MinY() || PlacePos.Y >= Env.MinY() + Env.Height())) return USE_FAIL; // :120, :145: no block can be set there
		const FVector Mid(PlacePos.X + 0.5, PlacePos.Y + 0.5, PlacePos.Z + 0.5); // playEmptySound :158-162 plays at pos
		const uint32 AtId = Connection->GetBlockStateAt(PlacePos.X, PlacePos.Y, PlacePos.Z);
		if (bWaterContent && FMCEnvironment::Get().Float(TEXT("minecraft:gameplay/water_evaporates")) != 0.0f) // EnvironmentAttributes.WATER_EVAPORATES (:121)
		{
			const float EvA = MCSoundManager::Rand(), EvB = MCSoundManager::Rand();
			MCSoundManager::Play(TEXT("block.fire.extinguish"), EMCSoundSource::Blocks, Mid, 0.5f, 2.6f + (EvA - EvB) * 0.8f); // :121-127 nether water evaporates: sound only, no block (:132)
		}
		else if (!bNoFluid && !(bWaterContent && Holder(AtId))) // a block that takes the water: only the server changes it (SimpleWaterloggedBlock.placeLiquid :26-37)
		{
			// :145 setBlock(pos, content.defaultFluidState().createLegacyBlock(), 11): the source is the level-0 state (LiquidBlock.java :58, :65)
			const FString FluidName = N == TEXT("lava_bucket") ? TEXT("lava") : TEXT("water");
			const uint32 FluidState = McPredictState(FluidName, TMap<FString, FString>(), TMap<FString, FString>{ { TEXT("level"), TEXT("0") } });
			McSetBlockLocal(PlacePos.X, PlacePos.Y, PlacePos.Z, FluidState);
		}
		// playEmptySound :149 / :138 (lava -> empty_lava, water_bucket -> empty, BLOCKS; the mob buckets keep their own NEUTRAL sound, MobBucketItem.java :42-44)
		if (N == TEXT("lava_bucket")) MCSoundManager::Play(TEXT("item.bucket.empty_lava"), EMCSoundSource::Blocks, Mid);
		else if (N == TEXT("water_bucket")) MCSoundManager::Play(TEXT("item.bucket.empty"), EMCSoundSource::Blocks, Mid);
		else MCSoundManager::Play(N == TEXT("axolotl_bucket") ? TEXT("item.bucket.empty_axolotl") : N == TEXT("tadpole_bucket") ? TEXT("item.bucket.empty_tadpole") : N == TEXT("sulfur_cube_bucket") ? TEXT("item.bucket.empty_sulfur_cube") : TEXT("item.bucket.empty_fish"), EMCSoundSource::Neutral, Mid);
		if (!bInf) FillResult(TEXT("bucket"), false); // :68-69 createFilledResult(getEmptySuccessItem): creative keeps the held stack (:101), otherwise the held stack becomes the bucket
		return USE_SUCCESS; // :69 SUCCESS.heldItemTransformedTo
	}
	return USE_PASS;
}

// Q200: TestBlock.useWithoutItem / TestInstanceBlock.useWithoutItem open the edit screen when the player is
// creative (canUseGameMasterBlocks) with empty hands, not spectator (m264 TestBlock.java:59-73, TestInstanceBlock.java:25-39;
// gates mirror MCUseWithoutItemScreen, MCUnrealPlayerController.cpp:3156-3209).
void MCUseWithoutItemScreen(AMCUnrealPlayerController* Self, UMCConnection* Conn); // MCUnrealPlayerController.cpp: command, structure and jigsaw blocks
static void MCUseTestBlockScreen(UMCConnection* Conn, const FPick& P)
{
	if (!Conn || !Conn->IsInPlay()) return;
	if (Conn->JoinGameGameType == 3) return; // SPECTATOR: MultiPlayerGameMode.java:332-334 skips the interaction
	if (GMCGameScreens.Kind != FMCGameScreens::EKind::None) return; // no screen is open (Gui.java:99-127 opens one at a time)
	if (P.Eid >= 0) return; // entity hit first (MultiPlayerGameMode.java:340-347), useWithoutItem is block-only
	if (!P.Block.bHit) return;
	const FIntVector Pos(P.Block.PosX, P.Block.PosY, P.Block.PosZ);
	const FString& Name = BlockName(Conn->GetBlockStateAt(Pos.X, Pos.Y, Pos.Z)); // BlockName, MCActions.cpp:236
	const bool bIsTest = Name == TEXT("test_block"), bIsTestInstance = Name == TEXT("test_instance_block");
	if (!bIsTest && !bIsTestInstance) return;
	if (!Conn->IsGameMaster()) return; // !canUseGameMasterBlocks -> PASS (TestBlock.java:66-68)
	const FNbtTag* NbtPtr = MCSpecial::Data(Pos); // MCSpecial::Data, World/MCSpecialBlocks.h:24
	FNbtTag EmptyNbt; // FNbtTag holds TUniquePtrs: no copy ctor, so bind by reference
	const FNbtTag& Nbt = NbtPtr ? *NbtPtr : EmptyNbt;
	if (bIsTest) GMCGameScreens.OpenTestBlock(Nbt, Pos);
	else GMCGameScreens.OpenTestInstance(Nbt, Pos);
}

// Q403: SignBlock.useItemOn client branch (SignBlock.java :95-119): only the result and the swing. The colour,
// glow, wax and the used item come from the server (:98-111 run for a ServerLevel only).
static void MCPActSignUse(const FIntVector& Pos, uint32 State, int32 Hand, bool bMayBuild)
{
	const FMCHudState::FSlot& SignSlotSrc = MCHandItem(Hand);
	const FString SignItem = SignSlotSrc.ItemId > 0 ? MCItemModels::NameOf(SignSlotSrc.ItemId) : FString();
	const FMCBlockState* SignBS = GMCBlockRegistry.GetState(State);
	TMap<FString, FString> SignProps = SignBS ? SignBS->Props : TMap<FString, FString>();
	const FNbtTag* SignNbt = MCSpecial::Data(Pos); // the sign text lives in the MCSpecial NBT (MCHud.cpp :579-599)
	const FNbtTag* SignWax = SignNbt ? SignNbt->Find(TEXT("is_waxed")) : nullptr;
	const bool bWaxed = SignWax && SignWax->B != 0; // SignBlockEntity.java :99 putBoolean("is_waxed", isWaxed)
	SignProps.Add(TEXT("waxed"), bWaxed ? TEXT("true") : TEXT("false"));
	SignProps.Add(TEXT("maybuild"), bMayBuild ? TEXT("true") : TEXT("false"));
	const FMCToolUse SignTu = MCToolUse_On(SignItem, BlockName(State), SignProps, nullptr);
	if (!SignTu.bSuccess) return; // unreachable per :115 (every outcome consumes), kept for safety
	if (SignTu.bSwing) // :115 SUCCESS -> SwingSource.PREDICTED (Minecraft.java :1868-1874); CONSUME (:115) has no swing
	{
		const FMCItemUse SignU = FMCItemUse::OfSlot(SignSlotSrc);
		GMCHand.Swing(Hand, SignU.InteractSwing, SignU.InteractTicks);
	}
}

// Q228: the client-side InteractionResult of entity interaction. MultiPlayerGameMode.interact (c264 :448-455)
// sends the interact packet, then player.interactOn (m264 Player.java:823-864): spectator -> PASS (:824-829),
// entity.interact/mobInteract consumes -> return (:837-843), else non-empty hand on a LivingEntity ->
// interactLivingEntity (:845-858), else PASS (:861). Minecraft.java:1849-1863: any Success stops the hand loop
// and swings, Pass falls through to useItem (:1885).
static int32 MCActMetaI(const FMCEntityRecord& E, int32 Key, int32 Def) { const FMCMetaValue* M = E.Metadata.Find(Key); return M ? M->IntVal : Def; } // synched entity data key
// isFood per type: tags resolved at VanillaItemTagsProvider.java:453-459 (HORSE/ZOMBIE_HORSE_FOOD), :478 (LLAMA_FOOD), :494 (COW_FOOD), :495 (SHEEP_FOOD).
static bool MCMobFoodOf(const FString& T, const FString& N)
{
	if (T == TEXT("zombie_horse")) return N == TEXT("red_mushroom"); // ZombieHorse.java:181-183 ZOMBIE_HORSE_FOOD = red mushroom only
	if (T == TEXT("llama") || T == TEXT("trader_llama")) return N == TEXT("wheat") || N == TEXT("hay_block"); // LLAMA_FOOD
	if (T == TEXT("cow") || T == TEXT("mooshroom") || T == TEXT("sheep")) return N == TEXT("wheat"); // COW_FOOD (AbstractCow.java:54-56), SHEEP_FOOD
	static const TCHAR* Horse[] = { TEXT("wheat"), TEXT("sugar"), TEXT("hay_block"), TEXT("apple"), TEXT("carrot"), TEXT("golden_carrot"), TEXT("golden_apple"), TEXT("enchanted_golden_apple") }; // HORSE_FOOD, skeleton horse inherits it
	for (const TCHAR* X : Horse) if (N == X) return true;
	return false;
}
static int32 MCInteractEntityResult(const UMCConnection& C, const FMCEntityRecord& E, const FMCHudState::FSlot& S, int32 Hand, bool bSneak, bool bSpectator, bool bGameMaster, int32 PlayerId, FMCTouch& Out)
{
	const auto Told = [&Out](const FMCTouch& X) { Out = X; return X.Result == EMCTouch::Success ? USE_SUCCESS : X.Result == EMCTouch::Consume ? USE_CONSUME : X.Result == EMCTouch::Server ? USE_SERVER : USE_PASS; };
	if (bSpectator) return USE_PASS; // MultiPlayerGameMode.java:452-454 spectator never interacts
	const FString T = E.TypeName.Replace(TEXT("minecraft:"), TEXT(""));
	static const TCHAR* NonMob[] = { TEXT("boat"), TEXT("raft"), TEXT("chest_boat"), TEXT("chest_raft"), TEXT("minecart"), TEXT("chest_minecart"), TEXT("furnace_minecart"), TEXT("hopper_minecart"), TEXT("tnt_minecart"), TEXT("command_block_minecart"), TEXT("spawner_minecart"), TEXT("item_frame"), TEXT("armor_stand"), TEXT("player") };
	bool bMob = true; for (const TCHAR* N : NonMob) if (T == N) { bMob = false; break; }
	if (bMob && E.IsLiving() && E.Health() <= 0.0f) return USE_PASS; // dead Mob -> PASS (Mob.java:1139-1141)
	const bool bHeld = S.ItemId > 0; const FString Held = bHeld ? MCItemModels::NameOf(S.ItemId) : FString();
	// Name tag: custom_name on the held stack -> client SUCCESS (Mob.java:1165-1170 checkAndHandleImportantInteractions, NameTagItem.java:17-33).
	if (bMob && bHeld && Held == TEXT("name_tag") && !S.CustomName.IsEmpty()) return USE_SUCCESS;
	// Entity.interact leash/shears path (Entity.java:2330-2403). Every Mob implements Leashable (Mob.java:101),
	// boats do too (AbstractBoat.java:54); minecarts (AbstractMinecart.java:51), armor stands and item frames do not.
	const bool bLeashable = bMob || T == TEXT("boat") || T == TEXT("raft") || T == TEXT("chest_boat") || T == TEXT("chest_raft");
	if (bLeashable && E.LeashHolder != 0)
	{
		if (Held == TEXT("shears")) return USE_SUCCESS; // shearOffAllLeashConnections (Entity.java:2357-2359)
		if (E.LeashHolder == PlayerId) return USE_SUCCESS; // unhook one's own lead (Entity.java:2367-2381)
	}
	if (bLeashable) if (const int32 First = Told(MCMobTouch_First(C, E, S, bSneak)); First != USE_PASS) return First; // spawn eggs, saddles and armour off with the shears, leads
	if (T == TEXT("villager")) return USE_SUCCESS; // Villager.java:262-291: tradingPlayer/isSleeping never true on the client, baby (:268-271) and adult (:290) -> SUCCESS
	if (T == TEXT("wandering_trader")) // WanderingTrader.java:105-125: adult -> SUCCESS_SERVER (:121), baby falls to the AgeableMob path
		return MCActMetaI(E, 16, 0) == 0 ? USE_SERVER : (Held == TEXT("golden_dandelion") ? USE_SUCCESS : USE_PASS); // baby + golden dandelion (AgeableMob.java:67-76)
	if (T == TEXT("boat") || T == TEXT("raft")) return bSneak ? USE_PASS : USE_SUCCESS; // AbstractBoat.java:718-728: client, not sneaking and in control -> SUCCESS
	if (T == TEXT("chest_boat") || T == TEXT("chest_raft")) return (E.Passengers.Num() > 0 || bSneak) ? USE_SUCCESS : USE_PASS; // AbstractChestBoat.java:75-93: seat taken or sneaking opens the container (:82-86, ContainerEntity.java:91-94)
	if (T == TEXT("minecart")) return (!bSneak && E.Passengers.Num() == 0) ? USE_CONSUME : USE_PASS; // Minecart.java:24-32: board, client CONSUME
	if (T == TEXT("tnt_minecart") || T == TEXT("spawner_minecart")) return USE_PASS; // no interact override: Entity.interact -> PASS (MinecartTNT.java, MinecartSpawner.java)
	if (T == TEXT("furnace_minecart")) return USE_SUCCESS; // MinecartFurnace.java:109-116 always SUCCESS
	if (T == TEXT("command_block_minecart")) return bGameMaster ? USE_SUCCESS : USE_PASS; // MinecartCommandBlock.java:89-99: !canUseGameMasterBlocks -> PASS, else open + SUCCESS
	if (T == TEXT("chest_minecart") || T == TEXT("hopper_minecart")) return USE_SUCCESS; // AbstractMinecartContainer.java:91-94 -> interactWithContainerVehicle SUCCESS
	if (T == TEXT("item_frame")) { const FMCMetaValue* F = E.Metadata.Find(9); return (F && F->ItemCount > 0) || bHeld ? USE_SUCCESS : USE_PASS; } // ItemFrame.java:379-381: client SUCCESS when the frame holds an item or the hand is not empty
	if (T == TEXT("armor_stand")) return bHeld && Held == TEXT("name_tag") && !S.CustomName.IsEmpty() ? USE_SUCCESS : USE_SERVER; // ArmorStand.java:188-225: client SUCCESS_SERVER (:199-201); the name tag lands in interactLivingEntity (Player.java:845-858)
	if (T == TEXT("horse") || T == TEXT("donkey") || T == TEXT("mule") || T == TEXT("llama") || T == TEXT("trader_llama") || T == TEXT("skeleton_horse") || T == TEXT("zombie_horse"))
	{
		const bool bVeh = E.Passengers.Num() > 0; // isVehicle (Entity.java:2761-2763)
		const bool bBaby = MCActMetaI(E, 16, 0) != 0;
		const bool bTamed = (MCActMetaI(E, 18, 0) & 4) != 0; // TamableAnimal.java:116 isTamed
		const bool bUndead = T == TEXT("zombie_horse") || T == TEXT("skeleton_horse");
		const bool bFood = bHeld && MCMobFoodOf(T, Held);
		if (T == TEXT("skeleton_horse") && !bTamed) return USE_PASS; // SkeletonHorse.java:174-176: untamed -> PASS
		if (bHeld && !bVeh && !(!bBaby && bTamed && bSneak) && (!bBaby || bUndead || Held == TEXT("golden_dandelion"))) // Horse.java:157-158 shouldOpenInventory = !baby && tamed && sneak; zombie/skeleton horse lack the g_d clause (ZombieHorse.java:150-151)
		{
			if (bFood) return USE_SERVER; // fedFood, client SUCCESS_SERVER (AbstractHorse.java:396-403)
			if (!bTamed) return USE_SUCCESS; // makeMad on an untamed horse (Horse.java:165-168)
			const bool bChested = T == TEXT("donkey") || T == TEXT("mule") || T == TEXT("llama") || T == TEXT("trader_llama");
			if (bChested && MCActMetaI(E, 19, 0) == 0 && Held == TEXT("chest")) return USE_SUCCESS; // equip the chest (AbstractChestedHorse.java:158-161)
		}
		// Animal.java:139-164, reached when riding or baby (AbstractHorse.java:617-618) or when nothing above matched.
		if (bFood) return bBaby && !bUndead && MCActMetaI(E, 17, 0) == 0 ? USE_SUCCESS : USE_CONSUME; // canAgeUp + usePlayerItem -> client SUCCESS (Animal.java:151-156, AgeableMob.java:220-222), else client CONSUME (:158-159)
		if (bBaby) return Held == TEXT("golden_dandelion") ? USE_SUCCESS : USE_PASS; // AgeableMob.java:67-76 canUseGoldenDandelion, baby else PASS
		return bVeh ? USE_PASS : USE_SUCCESS; // adult: open inventory when tamed+sneak or ride (AbstractHorse.java:621-624, :639-640); riding -> Animal -> PASS
	}
	if (T == TEXT("sheep"))
	{
		if (Held == TEXT("shears")) return USE_CONSUME; // client is never a ServerLevel -> CONSUME (Sheep.java:149-157)
		if (bHeld && Held.EndsWith(TEXT("_dye")) && E.IsLiving() && E.Health() > 0.0f && (MCActMetaI(E, 18, 0) & 16) == 0) // dye on an unshorn sheep (Sheep.java:158-170); the low four bits are its colour
		{
			static const TCHAR* const Dyes[16] = { TEXT("white_dye"), TEXT("orange_dye"), TEXT("magenta_dye"), TEXT("light_blue_dye"), TEXT("yellow_dye"), TEXT("lime_dye"), TEXT("pink_dye"), TEXT("gray_dye"), TEXT("light_gray_dye"), TEXT("cyan_dye"), TEXT("purple_dye"), TEXT("blue_dye"), TEXT("brown_dye"), TEXT("green_dye"), TEXT("red_dye"), TEXT("black_dye") };
			if (Held == Dyes[MCActMetaI(E, 18, 0) & 15]) return USE_CONSUME; Out.Sound = TEXT("item.dye.use"); Out.Source = 1; return USE_SUCCESS;
		}
		const bool bBaby = MCActMetaI(E, 16, 0) != 0;
		if (bHeld && Held == TEXT("wheat")) return bBaby && MCActMetaI(E, 17, 0) == 0 ? USE_SUCCESS : USE_CONSUME; // Animal.java:151-159, SHEEP_FOOD = wheat
		return bBaby && Held == TEXT("golden_dandelion") ? USE_SUCCESS : USE_PASS; // AgeableMob.java:67-76
	}
	if (T == TEXT("cow") || T == TEXT("mooshroom"))
	{
		if (T == TEXT("mooshroom"))
		{
			if (Held == TEXT("bowl") && MCActMetaI(E, 16, 0) == 0) return USE_SUCCESS; // suspicious stew (MushroomCow.java:101-123)
			if (Held == TEXT("shears") && MCActMetaI(E, 16, 0) == 0) return USE_SUCCESS; // shear the mushroom blocks (MushroomCow.java:124-131, readyForShearing :199-201)
			static const TCHAR* Flowers[] = { TEXT("dandelion"), TEXT("poppy"), TEXT("azure_bluet"), TEXT("red_tulip"), TEXT("orange_tulip"), TEXT("white_tulip"), TEXT("pink_dandelion"), TEXT("allium"), TEXT("blue_orchid"), TEXT("cornflower") }; // FlowerBlock items (SuspiciousEffectHolder.java:19-25, FlowerBlock.java:17)
			bool bFlower = false; for (const TCHAR* X : Flowers) if (Held == X) { bFlower = true; break; }
			if (bFlower && MCActMetaI(E, 16, 0) == 0 && MCActMetaI(E, 18, 0) == 1) return USE_SUCCESS; // brown mooshroom stews (MushroomCow.java:132-179, DATA_TYPE 18, brown 1 :280)
		}
		if (Held == TEXT("bucket") && MCActMetaI(E, 16, 0) == 0) { Out.Sound = TEXT("entity.cow.milk"); return USE_SUCCESS; } // milk an adult cow (AbstractCow.java:92-101); the server plays the sound to everybody else
		const bool bBaby = MCActMetaI(E, 16, 0) != 0;
		if (bHeld && Held == TEXT("wheat")) return bBaby && MCActMetaI(E, 17, 0) == 0 ? USE_SUCCESS : USE_CONSUME; // Animal.java:151-159, COW_FOOD = wheat
		return bBaby && Held == TEXT("golden_dandelion") ? USE_SUCCESS : USE_PASS; // AgeableMob.java:67-76
	}
	if (T == TEXT("allay"))
	{
		if (MCActMetaI(E, 16, 0) != 0 && Held == TEXT("amethyst_shard") && MCActMetaI(E, 17, 1) != 0) return USE_SUCCESS; // dancing + shard + canDuplicate (Allay.java:285-291, flag defaults true :147)
		if (E.Equip[0].IsEmpty() && bHeld) return USE_SUCCESS; // give an item (Allay.java:293-300)
		if (!E.Equip[0].IsEmpty() && Hand == 0 && !bHeld) return USE_SUCCESS; // take the held item with the main hand (Allay.java:302-313)
		return USE_PASS; // Allay extends PathfinderMob (Allay.java:72): Mob.mobInteract default PASS (Mob.java:1192-1194)
	}
	if (T == TEXT("copper_golem"))
	{
		if (!bHeld && !E.Equip[0].IsEmpty()) return USE_SUCCESS; // throw the stored item back (CopperGolem.java:217-223)
		if (Held == TEXT("shears") && E.Equip[7].ItemId > 0 && MCItemModels::NameOf(E.Equip[7].ItemId) == TEXT("poppy")) return USE_SUCCESS; // shear the poppy antenna (CopperGolem.java:227-234, antenna = EQUIPMENT_SLOT_ANTENNA :450-452, tag = poppy VanillaItemTagsProvider.java:500)
		return USE_PASS; // CopperGolem.java:236-238: client PASS (honeycomb/axe are server-only :240-255)
	}
	return T == TEXT("player") ? USE_PASS : Told(MCMobTouch_Mob(C, E, S, Hand, bSneak));
}

void AMCUnrealPlayerController::McStartUse(const FVector& Eye, const FVector& Dir) // Minecraft.startUseItem
{
	if (Act.bDestroying) return;
	Act.RightClickDelay = 4;
	if (GMCOwnRideHud.bHandsBusy) return;
	const FPick P = Pick(*Connection, Eye, Dir);
	const bool bHandsFull = MCHandItem(0).ItemId > 0 || MCHandItem(1).ItemId > 0;
	if (!(GMCPlayer.bCrouching && bHandsFull)) { MCUseWithoutItemScreen(this, Connection); MCUseTestBlockScreen(Connection, P); } // useWithoutItem whatever the hand holds (MultiPlayerGameMode.java:336-355): only sneaking with something in a hand skips the block; gates inside the helpers
	for (int32 Hand = 0; Hand < 2; ++Hand)
	{
		const FMCHudState::FSlot& S = MCHandItem(Hand); const FMCItemUse U = FMCItemUse::OfSlot(S);
		auto Swing = [&] { GMCHand.Swing(Hand, U.InteractSwing, U.InteractTicks); };
		if (P.Eid >= 0)
		{
			// Minecraft.startUseItem :1852-1854: an entity outside the world border stops the hand loop (return true).
			const FIntVector EP = FIntVector(FMath::FloorToInt32(P.EntityPos.X), FMath::FloorToInt32(P.EntityPos.Y), FMath::FloorToInt32(P.EntityPos.Z));
			if (!MCPActWithinBorder(EP.X, EP.Y, EP.Z)) return;
			{ const FVector L = P.Loc - P.EntityPos; Connection->SendInteract(P.Eid, (uint8)Hand, L.X, L.Y, L.Z, GMCPlayer.bCrouching); } // ServerboundInteractPacket sent before the mode/cooldown check (MultiPlayerGameMode.interact :451)
			if (const FMCEntityRecord* ER = Connection->EntityStore.Find(P.Eid)) // Q228: the client-side result per entity type and held item replaces the old Talks list
			{
				// MultiPlayerGameMode.interact :452-454: a hand on cooldown -> client result PASS.
				const FMCPActComps IC = MCPActScan(S.Ext.Patch);
				FMCTouch Touch; const bool bCold = MCPActOnCooldown(S, IC.CooldownGroup); int32 IR = bCold ? USE_PASS : MCInteractEntityResult(*Connection, *ER, S, Hand, GMCPlayer.bCrouching, GMCPlayer.bSpectator, Connection->IsGameMaster(), Connection->JoinGamePlayerId, Touch);
				if (IR == USE_PASS && !bCold && !GMCPlayer.bSpectator && ER->IsLiving() && MCMobTouch_Last(*Connection, *ER, S).Result == EMCTouch::Success) IR = USE_SUCCESS; // Player.interactOn :845-858
				UE_LOG(LogMCNoise, Log, TEXT("TOUCH %s with %s: %d"), *ER->TypeName, S.ItemId > 0 ? *MCItemModels::NameOf(S.ItemId) : TEXT("nothing"), IR);
				if (IR != USE_PASS && Touch.Sound) { const FVector At = Touch.Source ? ER->GetRenderPos() : GMCPlayer.Pos; MCSoundManager::Play(Touch.Sound, Touch.Source == 2 ? EMCSoundSource::Hostile : EMCSoundSource::Players, At, 1.0f, Touch.Source == 2 ? FMath::FRand() * 0.4f + 0.8f : 1.0f); }
				if (IR != USE_PASS && Touch.bTakesOne) MCPAct_Consume(Hand, Connection->IsInstabuild());
				if (IR == USE_SUCCESS && ER->TypeName.EndsWith(TEXT("command_block_minecart"))) GMCGameScreens.OpenMinecartCommand(Connection, P.Eid); // LocalPlayer.openMinecartCommandBlock (:633-635)
				if (IR != USE_PASS) { if (IR == USE_SUCCESS) Swing(); return; } // any Success stops the hand loop (Minecraft.java:1856-1862), PASS falls through to McUseItem (:1885)
			}
		}
		else if (P.Block.bHit)
		{
			const FMCBlockHit& H = P.Block; const bool bItemBlock = (FMCGameplayData::Get().Item(S.ItemId).Flags & FMCItemInfo::BlockItem) != 0;
			// MultiPlayerGameMode.useItemOn :317-319: outside the world border -> FAIL, no prediction/packet;
			// Minecraft.java :1879-1881 stops the hand loop on FAIL.
			if (!MCPActWithinBorder(H.PosX, H.PosY, H.PosZ)) return;
			const int32 UseSeq = Connection->BeginPredictedAction(); // startPrediction sequence (MultiPlayerGameMode.java :285-291), carried into the predicted placement below
			Connection->SendUseItemsOn(H.PosX, H.PosY, H.PosZ, (int8)H.Face, (uint8)Hand, H.CursorX, H.CursorY, H.CursorZ, H.bInside, false, UseSeq);
			if (!(GMCPlayer.bCrouching && bHandsFull)) { const uint32 St = Connection->GetBlockStateAt(H.PosX, H.PosY, H.PosZ); if (!BlockName(St).EndsWith(TEXT("campfire")) || MCItemModels::NameOf(S.ItemId).EndsWith(TEXT("_shovel"))) MCAmbientParticles::BlockUse(H.PosX, H.PosY, H.PosZ, St); } // campfire: only DOUSES_CAMPFIRES (shovels) douse
			const uint32 UseState = Connection->GetBlockStateAt(H.PosX, H.PosY, H.PosZ);
			if (Hand == 0 && !(GMCPlayer.bCrouching && bHandsFull) && FMCGameplayData::Get().HasUseAction(UseState))
			{
				const FString UseBN = BlockName(UseState); const FMCBlockState* UseBS = GMCBlockRegistry.GetState(UseState);
				const TMap<FString, FString> UseProps = UseBS ? UseBS->Props : TMap<FString, FString>();
				const bool bMayBuild = Connection->JoinGameGameType != MC264::GT_ADVENTURE; // mayBuild (Player.canBuild), RepeaterBlock.java:40, ComparatorBlock.java:124, CandleBlock.java:79
				// Candle family: the extinguish sound (AbstractCandleBlock.extinguish :84) must play exactly when
				// the click extinguishes, so the generic BlockUse is suppressed for the other candle outcomes.
				const bool bCandleFamily = UseBN == TEXT("candle") || UseBN.EndsWith(TEXT("_candle")) || UseBN == TEXT("candle_cake") || UseBN.EndsWith(TEXT("_candle_cake"));
				const bool bCandleCake = bCandleFamily && UseBN.EndsWith(TEXT("_cake"));
				const bool bCandleHit = !bCandleCake || H.CursorY > 0.5; // candleHit : hit above y + 0.5 (CandleCakeBlock.java:94-96)
				const bool bCandleOut = bCandleFamily && bCandleHit && S.ItemId == 0 && UseProps.FindRef(TEXT("lit")) == TEXT("true") && (bCandleCake || bMayBuild); // CandleBlock.java:79 / CandleCakeBlock.java:76 (the cake checks no mayBuild)
				// The comparator click (:130) plays after the mayBuild check (:124-126), so adventure silence there.
				if ((!bCandleFamily || bCandleOut) && !(UseBN == TEXT("comparator") && !bMayBuild)) MCSoundManager::BlockUse(FIntVector(H.PosX, H.PosY, H.PosZ), UseState);
				if (UseBN.StartsWith(TEXT("bee")) && MCItemModels::NameOf(S.ItemId) == TEXT("glass_bottle")) { const FString* Honey = UseBS ? UseBS->Props.Find(TEXT("honey_level")) : nullptr; if (Honey && *Honey == TEXT("5")) MCSoundManager::Play(TEXT("item.bottle.fill"), EMCSoundSource::Blocks, GMCPlayer.Pos); } // BeehiveBlock.useItemOn
				// Q359: the block's own use runs client-side first (MultiPlayerGameMode.performUseItemOn :344-353,
				// useItemOn then useWithoutItem with the empty hand). Every change below is predicted through the
				// UseSeq packet sent above, so the acknowledge reverts a wrong guess.
				bool bUseDone = true; // Swing + return; the PASS/CONSUME branches below clear it so the click falls through to the item use (Minecraft.java:1885)
				if (UseBN == TEXT("iron_door") || UseBN == TEXT("iron_trapdoor")) { // TrapDoorBlock.java:90-92 too
					 bUseDone = false; /* DoorBlock.java:197-199: PASS, no swing, no local sound; the held item's useOn runs below */ }
				else if (UseBN == TEXT("cake"))
				{
					const int32 CakeBites = FCString::Atoi(*UseProps.FindRef(TEXT("bites"))); // BITES IntegerProperty (CakeBlock.java:35-36)
					// CakeBlock.useItemOn :64-70: a candle on a fresh cake (bites 0) becomes a candle cake first.
					const FString CakeCandleItem = MCItemModels::NameOf(S.ItemId);
					if (S.ItemId > 0 && (CakeCandleItem == TEXT("candle") || CakeCandleItem.EndsWith(TEXT("_candle"))) && CakeBites == 0) // ItemTags.CANDLES (:64)
					{
						MCSoundManager::Play(TEXT("block.cake.add_candle"), EMCSoundSource::Blocks, FVector(H.PosX + 0.5, H.PosY + 0.5, H.PosZ + 0.5)); // :66 playSound(null, pos, CAKE_ADD_CANDLE, BLOCKS)
						McSetBlockLocal(H.PosX, H.PosY, H.PosZ, McPredictState(CakeCandleItem + TEXT("_cake"), UseProps, TMap<FString, FString>())); // :67 setBlockAndUpdate byCandle; the cake name is the candle name + "_cake"
						FMCHudState::FSlot& CakeSlot = GMCHudState.Inventory[36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; if (CakeSlot.Count > 0 && !Connection->IsInstabuild()) --CakeSlot.Count; // :65 itemStack.consume(1, player)
						Swing(); return; // :70 SUCCESS
					}
					// CakeBlock.useWithoutItem :77-89, then eat :91-108 on the client (:78-86).
					const bool bCanEat = GMCHudState.Food < 20; // Player.canEat(false) (Player.java:1585-1587) -> needsFood = food < 20 (FoodData.java:95-97); creative invulnerable not tracked
					if (bCanEat)
					{
						GMCHudState.Food = FMath::Clamp(GMCHudState.Food + 2, 0, 20); // FoodData.eat(2, 0.1F) (CakeBlock.java:97) -> add (FoodData.java:18-21)
						GMCHudState.Saturation = FMath::Clamp(GMCHudState.Saturation + 2.0f * 0.1f * 2.0f, 0.0f, (float)GMCHudState.Food); // saturationByModifier = nutrition * modifier * 2 (FoodConstants.java:30-32), clamped to foodLevel (FoodData.java:20)
						if (CakeBites < 6) { const uint32 CakeNew = McPredictState(UseBN, UseProps, TMap<FString, FString>{ { TEXT("bites"), FString::FromInt(CakeBites + 1) } }); if (CakeNew != UseState) McSetBlockLocal(H.PosX, H.PosY, H.PosZ, CakeNew); } // :100-101 setBlockAndUpdate with BITES+1
						else McSetBlockLocal(H.PosX, H.PosY, H.PosZ, 0); // :103 removeBlock, the whole cake vanishes at MAX_BITES = 6
						Swing(); return; // eat returns SUCCESS (:107)
					}
					if (S.ItemId == 0) return; // :83-85 CONSUME with an empty main hand: swallowed silently, no swing (Minecraft.java:1882-1884)
					bUseDone = false; // else :88 eat() -> PASS; the click falls through to the item use below
				}
				else if (UseBN.EndsWith(TEXT("_door")))
				{
					// DoorBlock.useWithoutItem :201-205: cycle OPEN, level.setBlock flag 10. The neighbour update
					// flips the other half with it (DoubleBlockHalf lower/upper, DoorBlock.java:46), so both are predicted.
					const bool bOpen = UseProps.FindRef(TEXT("open")) != TEXT("true");
					const FString OpenVal = bOpen ? TEXT("true") : TEXT("false");
					const uint32 DoorNew = McPredictState(UseBN, UseProps, TMap<FString, FString>{ { TEXT("open"), OpenVal } });
					if (DoorNew != UseState) McSetBlockLocal(H.PosX, H.PosY, H.PosZ, DoorNew);
					const FIntVector DoorOther(H.PosX, H.PosY + (UseProps.FindRef(TEXT("half")) == TEXT("upper") ? -1 : 1), H.PosZ);
					const FMCBlockState* DoorOtherBS = GMCBlockRegistry.GetState(Connection->GetBlockStateAt(DoorOther.X, DoorOther.Y, DoorOther.Z));
					if (DoorOtherBS && DoorOtherBS->Name == UseBN) McSetBlockLocal(DoorOther.X, DoorOther.Y, DoorOther.Z, McPredictState(UseBN, DoorOtherBS->Props, TMap<FString, FString>{ { TEXT("open"), OpenVal } }));
					Swing(); return; // :205 SUCCESS; the open/close sound is the local one from BlockUse above (DoorBlock.java:203)
				}
				else if (UseBN.EndsWith(TEXT("_trapdoor")))
				{
					// TrapDoorBlock.toggle :109-116: cycle OPEN, level.setBlock flag 2; sound local (:116, BlockUse above).
					const uint32 TrapNew = McPredictState(UseBN, UseProps, TMap<FString, FString>{ { TEXT("open"), UseProps.FindRef(TEXT("open")) == TEXT("true") ? TEXT("false") : TEXT("true") } });
					if (TrapNew != UseState) McSetBlockLocal(H.PosX, H.PosY, H.PosZ, TrapNew);
					Swing(); return;
				}
				else if (UseBN.EndsWith(TEXT("_fence_gate")))
				{
					// FenceGateBlock.useWithoutItem :133-152: closing keeps FACING; opening turns the gate to face
					// the player when it faced away (:138-141), Direction.fromYRot floor(yRot/90+0.5)&3 (Direction.java:299-301).
					const bool bGateOpen = UseProps.FindRef(TEXT("open")) == TEXT("true");
					TMap<FString, FString> GateKeep;
					if (bGateOpen) GateKeep.Add(TEXT("open"), TEXT("false")); // :134-136
					else
					{
						const int32 GateDir = FMath::FloorToInt32(McYaw / 90.0f + 0.5f) & 3;
						static const TCHAR* GateName[] = { TEXT("south"), TEXT("west"), TEXT("north"), TEXT("east") }; // BY_2D_DATA ordered by data2d (Direction.java:32-37, :61-64)
						static const TCHAR* GateOpp[] = { TEXT("north"), TEXT("east"), TEXT("south"), TEXT("west") }; // getOpposite (Direction.java:175-177)
						if (UseProps.FindRef(TEXT("facing")) == GateOpp[GateDir]) GateKeep.Add(TEXT("facing"), GateName[GateDir]); // :139-141
						GateKeep.Add(TEXT("open"), TEXT("true")); // :143
					}
					const uint32 GateNew = McPredictState(UseBN, UseProps, GateKeep);
					if (GateNew != UseState) McSetBlockLocal(H.PosX, H.PosY, H.PosZ, GateNew);
					Swing(); return; // :152 SUCCESS; sound opens?open:close (:147-150) is the local BlockUse one
				}
				else if (UseBN == TEXT("repeater"))
				{
					if (!bMayBuild) bUseDone = false; // RepeaterBlock.java:40-42: PASS, no swing; the item use below runs
					else
					{
						// :44 setBlockAndUpdate with DELAY cycled (1..4, BlockStateProperties.java:99); no sound at all.
						const int32 RepDelay = FCString::Atoi(*UseProps.FindRef(TEXT("delay")));
						const uint32 RepNew = McPredictState(UseBN, UseProps, TMap<FString, FString>{ { TEXT("delay"), FString::FromInt(RepDelay >= 4 ? 1 : RepDelay + 1) } });
						if (RepNew != UseState) McSetBlockLocal(H.PosX, H.PosY, H.PosZ, RepNew);
						Swing(); return; // :45 SUCCESS
					}
				}
				else if (UseBN == TEXT("comparator"))
				{
					if (!bMayBuild) bUseDone = false; // ComparatorBlock.java:124-126: PASS, no swing; the item use below runs
					else
					{
						// :128-131 cycle MODE, setBlock flag 2; the click sound with the cycled pitch (ComparatorBlock.java:129-130)
						// is the local BlockUse one (:293 computes it from the pre-cycle state, MODE cycle flips).
						const uint32 CompNew = McPredictState(UseBN, UseProps, TMap<FString, FString>{ { TEXT("mode"), UseProps.FindRef(TEXT("mode")) == TEXT("subtract") ? TEXT("compare") : TEXT("subtract") } });
						if (CompNew != UseState) McSetBlockLocal(H.PosX, H.PosY, H.PosZ, CompNew);
						Swing(); return; // :136 SUCCESS; refreshOutputState (:132-134) needs the block entity, skipped
					}
				}
				else if (UseBN.EndsWith(TEXT("_button")))
				{
					if (UseProps.FindRef(TEXT("powered")) == TEXT("true")) return; // CONSUME is a Success: Minecraft.startUseItem returns, the held item is not used. // ButtonBlock.java:77-79: CONSUME, no swing, no sound (BlockUse stays silent for powered, MCSoundManager.cpp:289); the item use below runs
					else
					{
						// press() :96-102: POWERED=true with setBlockAndUpdate, local click sound (:100, BlockUse above).
						const uint32 ButNew = McPredictState(UseBN, UseProps, TMap<FString, FString>{ { TEXT("powered"), TEXT("true") } });
						if (ButNew != UseState) McSetBlockLocal(H.PosX, H.PosY, H.PosZ, ButNew);
						Swing(); return; // :82 SUCCESS
					}
				}
				else if (bCandleFamily)
				{
					if (bCandleOut)
					{
						// AbstractCandleBlock.extinguish :72-86: LIT=false via setLit flag 11 (:88-90), smoke at the
						// particle offsets with velocity (0, 0.1, 0) (:78-80), CANDLE_EXTINGUISH sound (:84, played by
						// the BlockUse call above). CandleBlock.java:79-81 / CandleCakeBlock.java:76-78.
						const uint32 CandNew = McPredictState(UseBN, UseProps, TMap<FString, FString>{ { TEXT("lit"), TEXT("false") } });
					if (CandNew != UseState) McSetBlockLocal(H.PosX, H.PosY, H.PosZ, CandNew);
					const FVector CandBase(H.PosX, H.PosY, H.PosZ); const FVector CandVel(0.0, 0.1, 0.0); // :79 particle velocity (0, 0.1, 0)
					if (UseBN.EndsWith(TEXT("_cake"))) MCParticles::Add(TEXT("smoke"), CandBase + FVector(0.5, 1.0, 0.5), CandVel); // CandleCakeBlock.java:37 (8,16,8) * 0.0625
					else
					{
						const int32 CandCount = FMath::Clamp(FCString::Atoi(*UseProps.FindRef(TEXT("candles"))), 1, 4); // CANDLES IntegerProperty 1..4 (CandleBlock.java:66)
						static const FVector CandOff[4][4] = { // PARTICLE_OFFSETS (CandleBlock.java:42-59), scaled by 0.0625
							{ { 0.5, 0.5, 0.5 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } }, // 1 candle (:46)
							{ { 0.375, 0.4375, 0.5 }, { 0.625, 0.5, 0.4375 }, { 0, 0, 0 }, { 0, 0, 0 } }, // 2 (:47)
							{ { 0.5, 0.3125, 0.625 }, { 0.375, 0.4375, 0.5 }, { 0.5625, 0.5, 0.4375 }, { 0, 0, 0 } }, // 3 (:48)
							{ { 0.4375, 0.3125, 0.5625 }, { 0.625, 0.4375, 0.5625 }, { 0.375, 0.4375, 0.375 }, { 0.5625, 0.5, 0.375 } } // 4 (:49-57)
						};
						for (int32 CandI = 0; CandI < CandCount; ++CandI) MCParticles::Add(TEXT("smoke"), CandBase + CandOff[CandCount - 1][CandI], CandVel); // getParticleOffsets :161-163
					}
						Swing(); return; // CandleBlock.java:81 / CandleCakeBlock.java:78 SUCCESS
					}
					const FString CandItem = MCItemModels::NameOf(S.ItemId);
					if (bCandleCake && CandItem != TEXT("flint_and_steel") && CandItem != TEXT("fire_charge"))
					{
						// CandleCakeBlock.useItemOn :80 -> super (BlockBehaviour.java:208 TRY_WITH_EMPTY_HAND) ->
						// useWithoutItem :85-92: the cake part is eaten with CakeBlock.eat on the default cake state;
						// flint_and_steel/fire_charge return PASS at :74-75 instead.
						if (GMCHudState.Food < 20) // canEat(false) (Player.java:1585-1587)
						{
							GMCHudState.Food = FMath::Clamp(GMCHudState.Food + 2, 0, 20); // FoodData.eat(2, 0.1F) (FoodData.java:18-25)
							GMCHudState.Saturation = FMath::Clamp(GMCHudState.Saturation + 2.0f * 0.1f * 2.0f, 0.0f, (float)GMCHudState.Food); // FoodConstants.java:30-32
							McSetBlockLocal(H.PosX, H.PosY, H.PosZ, McPredictState(TEXT("cake"), TMap<FString, FString>(), TMap<FString, FString>{ { TEXT("bites"), TEXT("1") } })); // :86 CAKE.defaultBlockState(), eat :100-101 sets BITES 1 - the cake stays; dropResources (:88) spawns the candle item
							Swing(); return; // :91 SUCCESS
						}
						bUseDone = false; // :86 eat -> PASS (:92-94), no swing
					}
					else bUseDone = false; // super.useItemOn -> TRY_WITH_EMPTY_HAND/PASS, nothing local (CandleBlock.java:83, CandleCakeBlock.java:80)
				}
				else if (UseBN == TEXT("composter"))
				{
					// ComposterBlock.useItemOn :112-135: a compostable item into a not-full composter -> client
					// SUCCESS (:131), addLayer/consume/levelEvent are server-only (:124-129); everything else falls to
					// super (:133) = TRY_WITH_EMPTY_HAND (BlockBehaviour.java :208) -> useWithoutItem :138-146.
					const int32 CompostLevel = FCString::Atoi(*UseProps.FindRef(TEXT("level"))); // LEVEL_COMPOSTER "level" 0..8 (BlockStateProperties.java :110)
					if (CompostLevel == 8)
					{
						// extractProduce :160-171: the bone meal ItemEntity is server-only (:161-166); empty() writes
						// LEVEL=0 with setBlockAndUpdate (:173-177); COMPOSTER_EMPTY plays locally (:169, SoundEvents.java :283).
						MCSoundManager::Play(TEXT("block.composter.empty"), EMCSoundSource::Blocks, FVector(H.PosX + 0.5, H.PosY + 0.5, H.PosZ + 0.5));
						const uint32 CompostNew = McPredictState(UseBN, UseProps, TMap<FString, FString>{ { TEXT("level"), TEXT("0") } });
						if (CompostNew != UseState) McSetBlockLocal(H.PosX, H.PosY, H.PosZ, CompostNew);
						Swing(); return; // :142 SUCCESS
					}
					FMCItemValues CompVals; if (S.ItemId > 0) MCItemDefaultComponents(MCItemModels::NameOf(S.ItemId), CompVals);
					if (S.ItemId <= 0 || !CompVals.DefaultCompIds.Contains(85)) bUseDone = false; // no COMPOSTABLE (component 85): useWithoutItem :144 PASS, the held item's own use runs (a block is placed)
					// else :131 SUCCESS -> the swing below.
				}
				else if (UseBN == TEXT("flower_pot") || UseBN.StartsWith(TEXT("potted_")))
				{
					// FlowerPotBlock.useItemOn :47-71 then useWithoutItem :74-87, no sounds anywhere. POTTED_BY_CONTENT
					// (:31, :38): the pottable test here is the registry state "potted_<item>" existing.
					const FString PotItemName = MCItemModels::NameOf(S.ItemId);
					const FString PottedWant = TEXT("potted_") + PotItemName;
					bool bPottedFound = false;
					if (S.ItemId > 0 && bItemBlock)
						for (uint32 PotI = 0; PotI < (uint32)GMCBlockRegistry.States.Num(); ++PotI)
							if (GMCBlockRegistry.States[PotI].Name == PottedWant) { bPottedFound = true; break; }
					const bool bPotEmpty = UseBN == TEXT("flower_pot"); // isEmpty(): the bare pot holds no plant (FlowerPotBlock.java :94-96)
					if (bPottedFound)
					{
						if (!bPotEmpty) return; // :62-63 CONSUME on a pot that already holds a plant: silent, the item is not used (Minecraft.java :1882-1884)
						McSetBlockLocal(H.PosX, H.PosY, H.PosZ, McPredictState(PottedWant, TMap<FString, FString>(), TMap<FString, FString>())); // :66 setBlockAndUpdate with the potted variant
						FMCHudState::FSlot& PotSlot = GMCHudState.Inventory[36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; if (PotSlot.Count > 0 && !Connection->IsInstabuild()) --PotSlot.Count; // :69 itemStack.consume(1, player) — ItemStack.consume skips creative
						Swing(); return; // :70 SUCCESS
					}
					if (bPotEmpty) return; // :58-59 TRY_WITH_EMPTY_HAND -> :75-76 CONSUME on the empty pot: silent, no swing
					// Potted plant + a non-pottable held item: useWithoutItem :79-86 — the plant item joins the inventory
					// server-side (not predicted here), the pot resets locally.
					McSetBlockLocal(H.PosX, H.PosY, H.PosZ, McPredictState(TEXT("flower_pot"), TMap<FString, FString>(), TMap<FString, FString>())); // :84 setBlockAndUpdate(FLOWER_POT)
					Swing(); return; // :86 SUCCESS
				}
				else if (UseBN == TEXT("jukebox"))
				{
					// JukeboxBlock.useItemOn :113-119: a jukebox with a record -> TRY_WITH_EMPTY_HAND (:114) ->
					// useWithoutItem :94-101 HAS_RECORD -> popOutTheItem (server-only) + SUCCESS (:97). An empty jukebox
					// tries the held disc: JukeboxPlayable.tryInsertIntoJukebox :37-58 — the insertion is server-only
					// (:45-53), the client result is SUCCESS (:55). No local sound in either path.
					if (UseProps.FindRef(TEXT("has_record")) == TEXT("true")) { Swing(); return; } // :97 SUCCESS, the disc pops out server-side
					const bool bOwnSong = S.Ext.Pack && S.Ext.Pack->Has.Contains(TEXT("jukebox_playable")), bNoSong = S.Ext.Pack && S.Ext.Pack->Gone.Contains(TEXT("jukebox_playable")); // the component decides, not the item (JukeboxPlayable.java:38-41)
					if (S.ItemId > 0 && (bOwnSong || (!bNoSong && MCItemModels::NameOf(S.ItemId).StartsWith(TEXT("music_disc_"))))) { Swing(); return; } // :55 SUCCESS; the consumeAndReturn (:46) is server-only
					bUseDone = false; // :99 PASS -> no swing; the held item's use runs below (Minecraft.java :1885)
				}
				else if (UseBN.EndsWith(TEXT("_sign")))
				{
					// Q403: SignBlock.useItemOn client branch (SignBlock.java :95-119). Every outcome consumes
					// the click (:115 CONSUME or SUCCESS — both are Success, Minecraft.java :1882-1884), so the
					// hand loop stops here; the helper swings, consumes and predicts the NBT change.
					MCPActSignUse(FIntVector(H.PosX, H.PosY, H.PosZ), UseState, Hand, bMayBuild);
					return;
				}
				else if (UseBN.EndsWith(TEXT("_bed")))
				{
					// AbstractBedBlock.java:81-84: SUCCESS_SERVER. No local swing - the server's arm-animation
					// broadcast does it; Minecraft.startUseItem swings only for SwingSource.PREDICTED (:1868-1876).
					return;
				}
				else
				{
					const EMCBlockTouch Bt = MCBlockTouch(*Connection, UseBN, UseProps, S, Hand, H, bMayBuild, bItemBlock); UE_LOG(LogMCNoise, Log, TEXT("BLOCKTOUCH %s hand %d: %d"), *UseBN, Hand, (int32)Bt);
					if (Bt == EMCBlockTouch::Consume || Bt == EMCBlockTouch::Server) return; bUseDone = Bt == EMCBlockTouch::Success;
				}
				if (bUseDone) { Swing(); return; } // SUCCESS with SwingSource.PREDICTED (Minecraft.java:1868-1876)
				// PASS/CONSUME: no swing; the click falls through to the item use below (Minecraft.java:1885)
			}
			else if (Hand == 1 && S.ItemId > 0 && !(GMCPlayer.bCrouching && bHandsFull) && FMCGameplayData::Get().HasUseAction(UseState)) // useItemOn is asked for the other hand too: glowstone for the anchor, a bucket for the cauldron
			{
				const FMCBlockState* OffBS = GMCBlockRegistry.GetState(UseState); const EMCBlockTouch Bt = MCBlockTouch(*Connection, BlockName(UseState), OffBS ? OffBS->Props : TMap<FString, FString>(), S, 1, H, Connection->JoinGameGameType != MC264::GT_ADVENTURE, bItemBlock);
				if (Bt != EMCBlockTouch::Pass) { if (Bt == EMCBlockTouch::Success) Swing(); return; }
			}
			// MultiPlayerGameMode.performUseItemOn :357: a hand on cooldown skips the whole itemStack.useOn
			// section, client result PASS (:375-376); the click falls through to McUseItem below.
			const FMCPActComps UC = MCPActScan(S.Ext.Patch);
			const bool bOnCd = MCPActOnCooldown(S, UC.CooldownGroup);
			// ItemStack.useOn (MultiPlayerGameMode.java :357-374), after the block's own useItemOn (:344-347)
			// did not consume the click and before BlockItem placement; the UseItemsOn packet above is the one
			// startPrediction sends (:322-325), so it goes out once.
			const bool bMayUseItem = Connection->JoinGameGameType != MC264::GT_ADVENTURE || !MCPActAdventureRestricted(S, Connection->GetBlockStateAt(H.PosX, H.PosY, H.PosZ), true); // ItemStack.useOn (:363): without mayBuild only an item with a matching can_place_on
			if (S.ItemId > 0 && !bOnCd)
			{
				const uint32 TuState = Connection->GetBlockStateAt(H.PosX, H.PosY, H.PosZ);
				const FMCBlockState* TuBS = GMCBlockRegistry.GetState(TuState);
				const TMap<FString, FString> TuProps = TuBS ? TuBS->Props : TMap<FString, FString>();
				const FIntVector TuPos(H.PosX, H.PosY, H.PosZ), TuRel = TuPos + FaceOf(H.Face);
				// Q403: a sign takes the SignBlock.useItemOn branch (SignBlock.java :95-119) instead of the generic
				// tool-use path — hand 1, sneaking, or a sign state without the use-action flag land here.
				if (!GMCPlayer.bCrouching && BlockName(TuState).EndsWith(TEXT("_sign"))) // sneaking with an item skips the block (MultiPlayerGameMode.performUseItemOn)
				{
					MCPActSignUse(FIntVector(H.PosX, H.PosY, H.PosZ), TuState, Hand, Connection->JoinGameGameType != MC264::GT_ADVENTURE); // the same mayBuild approximation the chain above uses
					return;
				}
				const FMCRuleWorld TuWorld = MCBlockRules::World(*Connection, GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr);
				FMCToolTarget TuTarget; TuTarget.World = &TuWorld; TuTarget.Pos = TuPos; TuTarget.Face = H.Face; TuTarget.bSneaking = GMCPlayer.bCrouching;
				TuTarget.bBlockingIntent = Hand == 0 && !GMCPlayer.bCrouching && FMCItemUse::OfSlot(MCHandItem(1)).Use == FMCItemUse::Block; // only the block transformers ask this, not bone meal, flint and steel, honeycomb ...
				TuTarget.bPortalDimension = Connection->JoinGameSpawnDimension == TEXT("minecraft:overworld") || Connection->JoinGameSpawnDimension == TEXT("minecraft:the_nether");
				const FString& TuItem = MCItemModels::NameOf(S.ItemId);
				if (S.Ext.Patch.Num()) // BLOCK_TRANSFORMER of the stack itself (BlockTransformer.STREAM_CODEC: the number of the entry)
				{
					static const int32 TuComp = [] { for (int32 i = 0; i < (int32)MCItemIcons::GCompTypeCount; ++i) if (FCStringAnsi::Strcmp(MCItemIcons::GCompTypes[i].Name, "block_transformer") == 0) return i; return -1; }(); TArray<uint8> TuBytes; bool bTuGone = false;
					if (TuComp >= 0 && MCMenu_PatchValue(S.Ext.Patch, TuComp, TuBytes, bTuGone)) { if (bTuGone) TuTarget.Transformer = TEXT("-"); else { FMCReader TuR(TuBytes.GetData(), TuBytes.Num()); TuTarget.Transformer = MCEntity_RegistryName(TEXT("minecraft:block_transformer"), TuR.ReadVarInt()); } }
				}
				const bool bDouse = TuItem.EndsWith(TEXT("_shovel")) && BlockName(TuState).EndsWith(TEXT("campfire")) && !GMCPlayer.bCrouching; // the block's own use needs no mayBuild
				const FMCToolUse Tu = bMayUseItem || bDouse ? MCToolUse_On(TuItem, BlockName(TuState), TuProps, &TuTarget) : FMCToolUse();
				if (!TuTarget.Transformer.IsEmpty() || Tu.bSuccess) UE_LOG(LogMCNoise, Log, TEXT("TOOLUSE %s %s on %s: %d %s"), *TuItem, *TuTarget.Transformer, *BlockName(TuState), Tu.bSuccess, *Tu.Sound);
				if (Tu.bFail) return; // Minecraft.java :1879-1881
				if (bMayUseItem && !Tu.bSuccess)
				{
					uint32 OtherState = 0; const int32 CountWas = S.Count, Other = MCPAct_UseOnOther(*Connection, TuItem, Hand, H, BlockName(TuState), OtherState);
					if (Other) UE_LOG(LogMCNoise, Log, TEXT("USEON %s: %s"), *TuItem, Other > 0 ? TEXT("success") : TEXT("stop"));
					if (Other < 0) return;
					if (Other > 0)
					{
						if (OtherState) McSetBlockLocal(TuPos.X, TuPos.Y, TuPos.Z, OtherState);
						Swing(); if (Connection->IsInstabuild() || (S.Count > 0 && S.Count != CountWas)) GMCHand.ItemUsed(Hand); return;
					}
				}
				if (Tu.bSuccess)
				{
					if (!Tu.Sound.IsEmpty()) for (int32 i = 0; i < (Tu.bHalfSound && TuProps.Contains(TEXT("type")) && TuProps.FindRef(TEXT("type")) != TEXT("single") && BlockName(TuState).EndsWith(TEXT("copper_chest")) ? 2 : 1); ++i) MCSoundManager::Play(Tu.Sound, EMCSoundSource::Blocks, FVector(H.PosX + 0.5, H.PosY + 0.5, H.PosZ + 0.5)); // level.playSound(player, pos, .., BLOCKS)
					if (Tu.LevelEvent != 0) // level.levelEvent(player, id, pos, 0): 3003 wax on, 3004 wax off, 3005 scrape
					{
						MCSoundManager::OnLevelEvent(Tu.LevelEvent, 0, TuPos.X, TuPos.Y, TuPos.Z, false, TuState);
						if (Tu.bChestHalf && BlockName(TuState).EndsWith(TEXT("copper_chest")) && TuProps.FindRef(TEXT("type")) != TEXT("single")) // ChestBlock.getConnectedBlockPos: LEFT -> facing clockwise, RIGHT -> counter-clockwise
						{
							const FString Facing = TuProps.FindRef(TEXT("facing")); const int32 F = Facing == TEXT("north") ? 0 : Facing == TEXT("east") ? 1 : Facing == TEXT("south") ? 2 : 3; static const FIntVector Side[4] = { { 0, 0, -1 }, { 1, 0, 0 }, { 0, 0, 1 }, { -1, 0, 0 } };
							const FIntVector O = TuPos + Side[(F + (TuProps.FindRef(TEXT("type")) == TEXT("left") ? 1 : 3)) & 3]; MCSoundManager::OnLevelEvent(Tu.LevelEvent, 0, O.X, O.Y, O.Z, false, Connection->GetBlockStateAt(O.X, O.Y, O.Z));
						}
					}
					const auto Predict = [&](const FIntVector& At, uint32 Old, uint32 New)
					{
						if (New != Old) McSetBlockLocal(At.X, At.Y, At.Z, New);
					};
					if (!Tu.NewBlock.IsEmpty() || !Tu.KeepProps.IsEmpty()) Predict(TuPos, TuState, McPredictState(Tu.NewBlock.IsEmpty() ? BlockName(TuState) : Tu.NewBlock, TuProps, Tu.KeepProps));
					if (Tu.RelState) Predict(TuRel, Connection->GetBlockStateAt(TuRel.X, TuRel.Y, TuRel.Z), Tu.RelState);
					const bool bShrinks = (Tu.Consume >= 0 ? Tu.Consume > 0 && MCMenu_MaxStack(S) > 1 : TuItem == TEXT("honeycomb") || TuItem == TEXT("fire_charge")) && !Connection->IsInstabuild(), bItemUsed = Connection->IsInstabuild() || (bShrinks && S.Count > 1); // Minecraft.java: the hand only dips when the stack changed its size and is not empty, or in creative
					if (bShrinks) { FMCHudState::FSlot& Slot = GMCHudState.Inventory[Hand == 1 ? 45 : 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; if (Slot.Count > 0) --Slot.Count; } // shrink(1) on both sides; creative puts the count back (MultiPlayerGameMode.java :360-363)
					if (Tu.bSwing) { Swing(); if (bItemUsed) GMCHand.ItemUsed(Hand); } // Success with SwingSource.PREDICTED, Minecraft.java :1868-1874
					return; // Success returns whatever the swing source was, Minecraft.java :1876
				}
			}
			// ItemStack.useOn (:360-376) -> BlockItem.useOn (:42-54). In adventure without a matching can_place_on, and for lily pads, the answer is PASS: the item's own use follows below.
			if (const FString PlItem = MCItemModels::NameOf(S.ItemId); S.ItemId > 0 && bItemBlock && !bOnCd && bMayUseItem && !MCPlace_OnFluid(PlItem))
			{
				FMCPlaced Placed;
				if (MCPlace_Predict(*Connection, GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr, H, PlItem, Hand, Placed))
				{
					for (const FMCPlaced::FChange& C : Placed.Blocks) McSetBlockLocal(C.Pos.X, C.Pos.Y, C.Pos.Z, C.State); // Level.setBlock while predicting: the server's state of each is kept until the ack
					UE_LOG(LogMCNoise, Log, TEXT("PLACED %s at (%d,%d,%d) state %u, %d blocks%s"), *PlItem, Placed.Pos.X, Placed.Pos.Y, Placed.Pos.Z, Placed.State, Placed.Blocks.Num(), Placed.bCertain ? TEXT("") : TEXT(", not certain"));
					const bool bDip = MCPAct_Placed(Placed, PlItem, Hand, Connection->IsInstabuild()); Swing(); if (bDip) GMCHand.ItemUsed(Hand); return; // SUCCESS
				}
				if (U.Use == FMCItemUse::Eat || U.Use == FMCItemUse::Drink) // carrots, potatoes, berries: BlockItem.useOn calls use() itself (:46-52), the server does the same from the packet above
				{
					const FMCItemInfo& I = FMCGameplayData::Get().Item(S.ItemId); if (!(I.Flags & FMCItemInfo::Food) || (I.Flags & FMCItemInfo::AlwaysEdible) || GMCHudState.Food < 20 || Connection->IsInstabuild()) GMCHand.StartUse(Hand);
				}
				UE_LOG(LogMCNoise, Log, TEXT("PLACED nothing: %s does not fit"), *PlItem); return; // FAIL: no swing, and the other hand is not asked (Minecraft.startUseItem :1879-1881)
			}
			if (U.Use == FMCItemUse::Brush && !bOnCd) { GMCHand.StartUse(Hand); return; } // BrushItem.useOn
		}
		const FMCHudState::FSlot Before = S; const int32 R = McUseItem(Hand, Eye, Dir); if (R == USE_SUCCESS && U.UseTicks <= 0) MCAct_AfterUse(Before); // ItemStack.use :390-397
		if (R >= USE_CONSUME) { if (R == USE_SUCCESS) Swing(); GMCHand.ItemUsed(Hand); return; }
	}
}

void AMCUnrealPlayerController::McTickUse() // LivingEntity.updatingUsingItem
{
	FMCHand& H = GMCHand; const int32 Me = Connection->JoinGamePlayerId; H.bFishing = false;
	for (const auto& KV : Connection->EntityStore.Entities) if (KV.Value.ObjectData == Me && KV.Value.TypeName.EndsWith(TEXT("fishing_bobber"))) H.bFishing = true;
	if (!H.bUsing) return;
	if (MCHandItem(H.UseHand).ItemId != H.UseItemId) { H.StopUse(); return; }
	const FMCItemUse U = FMCItemUse::OfSlot(MCHandItem(H.UseHand));
	if ((U.Use == FMCItemUse::Eat || U.Use == FMCItemUse::Drink) && H.UsedTicks() > (int32)(U.UseTicks * 0.21875f) && H.UseRemaining % 4 == 0) H.ConsumeSound();
	if (U.Use == FMCItemUse::Brush) // BrushItem.onUseTick (:56-94)
	{
		const double PR = FMath::DegreesToRadians((double)McPitch), YR = FMath::DegreesToRadians((double)McYaw); const FVector View(-FMath::Sin(YR) * FMath::Cos(PR), -FMath::Sin(PR), FMath::Cos(YR) * FMath::Cos(PR));
		const FPick Look = Pick(*Connection, FVector(McX, McY + (double)GMCPlayer.EyeHeight(), McZ), View); const FMCBlockHit& Hit = Look.Block;
		if (H.UseRemaining < 0 || Look.Eid >= 0 || !Hit.bHit) { H.StopUse(); return; } // releaseUsingItem: no block under the crosshair any more; the server sees the same
		if ((H.UseTotal - H.UseRemaining + 1) % 10 == 5)
		{
			const uint32 BrushedId = Connection->GetBlockStateAt(Hit.PosX, Hit.PosY, Hit.PosZ); const FString& B = BlockName(BrushedId);
			MCParticles::Brush(FVector(Hit.PosX + Hit.CursorX, Hit.PosY + Hit.CursorY, Hit.PosZ + Hit.CursorZ), Hit.Face, BrushedId, View, (H.UseHand == 0) == (GMCHud.MainArm != 0));
			MCSoundManager::Play(B == TEXT("suspicious_sand") ? TEXT("item.brush.brushing.sand") : B == TEXT("suspicious_gravel") ? TEXT("item.brush.brushing.gravel") : TEXT("item.brush.brushing.generic"), EMCSoundSource::Blocks, FVector(Hit.PosX + 0.5, Hit.PosY + 0.5, Hit.PosZ + 0.5));
		}
	}
	--H.UseRemaining;
}

void AMCUnrealPlayerController::McDrawHand(float Partial, const FVector& Cam, const FRotator& Rot, float Fov)
{
	if (!HandMesh)
	{
		AActor* A = GetWorld()->SpawnActor<AActor>(); if (!A) return;
		HandMesh = NewObject<UProceduralMeshComponent>(A, TEXT("Hand")); A->SetRootComponent(HandMesh); HandMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); HandMesh->SetCastShadow(false);
		HandMesh->SetTranslucentSortPriority(30000); HandMesh->SetBoundsScale(20.0f); HandMesh->RegisterComponent();
	}
	{ const FMCSkin S = MCSkin_OfPlayer(Connection->GetProfileId()); GMCHand.bSlim = S.bSlim; GMCHand.Skin = S.Body; }
	// GameRenderer.renderItemInHand :375-379: hasPlayer && cameraType.isFirstPerson() && !entityRenderState.isSleeping && !isHudHidden && gameMode != SPECTATOR.
	// The hand is only drawn in first person (the call site gates McCameraType == 0, MCUnrealPlayerController.cpp:4077), so the camera entity is the own player.
	const bool bDrawHand = !GMCPlayer.bSpectator && !GMCPlayer.bSleeping && !GMCHud.bHidden;
	HandMesh->SetVisibility(bDrawHand); if (!bDrawHand) return;
	const UMCWorldManager* WM = GetWorld()->GetSubsystem<UMCWorldManager>(); const FVector E = GMCPlayer.CameraPos(Partial); const int32 X = FMath::FloorToInt32(E.X), Y = FMath::FloorToInt32(E.Y), Z = FMath::FloorToInt32(E.Z);
	const FVector2D Light(WM ? WM->GetBlockLight(X, Y, Z) * 16 : 0, WM && FMCEnvironment::Get().HasSkyLight() ? WM->GetSkyLight(X, Y, Z) * 16 : 0);
	static IConsoleVariable* Bob = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.bobview"));
	// Camera.calculateHudFov (:235-237) = modifyFovBasedOnDeathOrFluid(partial, 70.0F); the hand projects with it (GameRenderer.java:670-672 cameraState.hudFov).
	const float HandFov = (float)MCFov_ModifyDeathOrFluid(70.0, GMCPlayer.bDead, GMCPlayer.bEyeInWater || GMCPlayer.bEyeInLava, Partial, GMCOptions.Get(TEXT("fovEffectScale"))); // options.fovEffectScale (Camera.java:240)
	GMCHand.Draw(HandMesh, Partial, McPitch, GMCHudViewY, Cam, Rot, Fov, HandFov, Light, !Bob || Bob->GetInt() != 0);
}

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // MCConnection.cpp:4459 registry names synced in wire order

// TridentItem.releaseUsing (TridentItem.java:62-119), predicted on release: the client sends RELEASE_USE_ITEM and
// runs releaseUsing itself (MultiPlayerGameMode.java:517-521 packet then player.releaseUsingItem()). The :77-89
// ServerLevel block is server-only; client outcome with riptide strength > 0 + water/rain + !passenger: push along
// the look vector (:91-101), spin attack (:102), hop when on ground (:103-106), trident sound (:108). Strength 0
// falls through the :70 gate to :110-112 -> plain throw is a client no-op.
static void MCRiptideRelease(AMCUnrealPlayerController* PC)
{
	if (!GMCHand.bUsing || FMCItemUse::Of(GMCHand.UseItemId).Use != FMCItemUse::Trident) return; // getUseAnimation = TRIDENT (TridentItem.java:52-54)
	if (MCHandItem(GMCHand.UseHand).ItemId != GMCHand.UseItemId) return; // LivingEntity.releaseUsingItem :3585-3589 isSameItem gate
	const int32 TimeHeld = 72000 - GMCHand.UseRemaining; // :64 getUseDuration() (72000, :57-58) - getUseItemRemainingTicks()
	if (TimeHeld < 10) return; // :65-67 if (timeHeld < 10) return false
	const float Strength = MCPAct_SpinStrength(MCHandItem(GMCHand.UseHand)); // :69
	if (!(Strength > 0.0f)) return; // :70 + :110-112: strength 0 -> return false
	if (!(MCPAct_InWaterOrRain() && !GMCPlayer.bPassenger)) return; // :70 player.isInWaterOrRain() && !player.isPassenger(), else :113-115 return false
	const FMCHudState::FSlot& RelSlot = MCHandItem(GMCHand.UseHand);
	if (RelSlot.MaxDamage > 0 && RelSlot.Damage >= RelSlot.MaxDamage - 1) return; // :71-73 itemStack.nextDamageWillBreak() (ItemStack.java:449-451)
	const double YR = (double)GMCPlayer.YRot * UE_DOUBLE_PI / 180.0, XR = (double)GMCPlayer.XRot * UE_DOUBLE_PI / 180.0; // :92-93 getYRot()/getXRot() degrees
	double XD = -FMath::Sin(YR) * FMath::Cos(XR), YD = -FMath::Sin(XR), ZD = FMath::Cos(YR) * FMath::Cos(XR); // :94-96
	const double Dist = FMath::Sqrt(XD * XD + YD * YD + ZD * ZD); // :97 Mth.sqrt(xd * xd + yd * yd + zd * zd)
	XD *= Strength / Dist; YD *= Strength / Dist; ZD *= Strength / Dist; // :98-100 xd *= riptideStrength / dist
	const UMCConnection* Conn = PC->Connection; // same world view as TickMcPhysics (MCUnrealPlayerController.cpp:2815-2817)
	FMCPhysWorld W;
	W.GetState = [Conn](int32 X, int32 Y, int32 Z) { return Conn->GetBlockStateAt(X, Y, Z); };
	W.IsChunkLoaded = [Conn](int32 CX, int32 CZ) { return Conn->Chunks.Contains(((int64)CX << 32) | (uint32)CZ); };
	GMCPlayer.RiptideLaunch((float)XD, (float)YD, (float)ZD, W); // :101
	PC->McX = GMCPlayer.Pos.X; PC->McY = GMCPlayer.Pos.Y; PC->McZ = GMCPlayer.Pos.Z; // moved outside of the physics tick: not a teleport
	GMCHand.bAutoSpin = true; // :102 startAutoSpinAttack(20, 8.0F, stack): flag bit 4 is synced back from the server (MCConnection.cpp:3641-3647)
	// :108 level.playSound(null, player, ...): silent on the client, the server sends the sound to everyone, this player included.
}

// Minecraft.handleKeybinds, once per client tick and before the player moves.
void AMCUnrealPlayerController::TickMcActions()
{
	// Q431 #2: a screen open pins missTime to 10000 (Minecraft.java:1923-1925 gui.screen() != null); it only
	// decrements with no screen (:1930-1932). MouseHandler.java:423 grabMouse pins it to 10000 too.
	// IsLookInputIgnored() is the ported gui.screen() != null (bUICapture MCUnrealPlayerController.cpp:1227-1232
	// covers every screen: menus, containers, chat, death, HUD screens, the silent pause).
	const bool bMcScreenOpen = IsLookInputIgnored();
	if (bMcScreenOpen) Act.MissTime = 10000;
	else if (Act.MissTime > 0) --Act.MissTime;
	if (Act.RightClickDelay > 0) --Act.RightClickDelay;
	// ToggleKeyMapping.java:34-42: toggleAttack/toggleUse (Options.java:667-670, MOUSE 1/3) flip a sticky state on the press edge; release does nothing.
	static bool bAttackRawPrev = false, bUseRawPrev = false; // press-edge trackers; the stickies are GMCTgAttackDown/GMCTgUseDown (file scope, Q500: the screen edge and the respawn reset touch them)
	const bool bRawAttack = McKeyDown(MCBoundKey(TEXT("key.attack")), TEXT("attack")), bRawUse = McKeyDown(MCBoundKey(TEXT("key.use")), TEXT("use")); // Q365b: Options.java:667-670, default MOUSE 1/3
	bool bAttack = bRawAttack, bUse = bRawUse;
	if (GMCOptions.Get(TEXT("toggleAttack")) != 0.0) { if (bRawAttack && !bAttackRawPrev) GMCTgAttackDown = !GMCTgAttackDown; bAttack = GMCTgAttackDown; }
	if (GMCOptions.Get(TEXT("toggleUse")) != 0.0) { if (bRawUse && !bUseRawPrev) GMCTgUseDown = !GMCTgUseDown; bUse = GMCTgUseDown; }
	bAttackRawPrev = bRawAttack; bUseRawPrev = bRawUse;
	int32 AttackClicks = FMath::Max(Act.AttackClicks, bAttack && !Act.bAttackHeld ? 1 : 0), UseClicks = FMath::Max(Act.UseClicks, bUse && !Act.bUseHeld ? 1 : 0);
	Act.AttackClicks = Act.UseClicks = 0; Act.bAttackHeld = bAttack; Act.bUseHeld = bUse;
	if (!Connection || !Connection->IsInPlay() || !FMCGameplayData::Get().IsLoaded()) return;
	McEnsureCarried(*Connection, Act); // MultiPlayerGameMode.tick :293-294: ensureHasSentCarriedItem every client tick
	if (GMCDeathOpen || IsLookInputIgnored()) { McStopDestroy(); if (GMCDeathOpen) { McDriveCracks(); return; } }
	if (GMCPlayer.bSpectator) // Q322 entry 2: spectator clicks — Minecraft.startAttack :1774-1781, startUseItem :1832-1896
	{
		McStopDestroy(); McEnsureCarried(*Connection, Act); // MultiPlayerGameMode.tick :293-294
		if (!IsLookInputIgnored())
		{
			const FVector SEye(McX, McY + (double)GMCPlayer.EyeHeight(), McZ);
			const double SPR = FMath::DegreesToRadians((double)McPitch), SYR = FMath::DegreesToRadians((double)McYaw);
			const FVector SDir(-FMath::Sin(SYR) * FMath::Cos(SPR), -FMath::Sin(SPR), FMath::Cos(SYR) * FMath::Cos(SPR));
			if (UseClicks > 0) Act.RightClickDelay = 4; // Minecraft.java :1833-1834: set before the handsBusy check
			if (!GMCOwnRideHud.bHandsBusy) // :1835
			{
				for (; AttackClicks > 0 && Act.MissTime <= 0; --AttackClicks) // startAttack :1758-1760 missTime first, then :1774-1781: a SPECTATOR_ACTION packet only, no swing, no punch
				{
					const FPick SP = Pick(*Connection, SEye, SDir);
					FMCWriter SW; SW.WriteBool(SP.Eid >= 0); if (SP.Eid >= 0) SW.WriteVarInt(SP.Eid);
					Connection->SendPlayPacket(0x3F, SW.Data); // ServerboundSpectatorActionPacket OPTIONAL_VAR_INT (GameProtocols.java :132, spectate :440-442 / spectatorNoAction :444-446)
				}
				for (; UseClicks > 0; --UseClicks) // startUseItem :1840-1893: interact/useItemOn packets per hand, client results PASS/CONSUME, no swing
				{
					const FPick SP = Pick(*Connection, SEye, SDir);
					if (SP.Eid >= 0)
					{
						const FIntVector EP = FIntVector(FMath::FloorToInt32(SP.EntityPos.X), FMath::FloorToInt32(SP.EntityPos.Y), FMath::FloorToInt32(SP.EntityPos.Z));
						if (!MCPActWithinBorder(EP.X, EP.Y, EP.Z)) continue; // :1852-1854: entity outside the world border stops the hand loop
						const FVector L = SP.Loc - SP.EntityPos;
						for (int32 Hand = 0; Hand < 2; ++Hand) Connection->SendInteract(SP.Eid, (uint8)Hand, L.X, L.Y, L.Z, GMCPlayer.bCrouching); // MultiPlayerGameMode.interact :451 packet per hand; spectator result PASS (:452-454), then useItem PASS without packet (:381-383)
					}
					else if (SP.Block.bHit)
					{
						if (MCPActWithinBorder(SP.Block.PosX, SP.Block.PosY, SP.Block.PosZ)) // useItemOn :317-319 border FAIL
							for (int32 Hand = 0; Hand < 2; ++Hand) { const int32 Seq = Connection->BeginPredictedAction(); Connection->SendUseItemsOn(SP.Block.PosX, SP.Block.PosY, SP.Block.PosZ, (int8)SP.Block.Face, (uint8)Hand, SP.Block.CursorX, SP.Block.CursorY, SP.Block.CursorZ, SP.Block.bInside, false, Seq); } // :322-325 startPrediction per hand; performUseItemOn spectator CONSUME (:332-334), CONSUME is neither Success nor Fail so useItem runs (:1885) and PASSes without a packet (:381-383)
					}
				}
			}
		}
		McDriveCracks(); return;
	}

	const FVector Eye(McX, McY + (double)GMCPlayer.EyeHeight(), McZ);
	const double PR = FMath::DegreesToRadians((double)McPitch), YR = FMath::DegreesToRadians((double)McYaw);
	const FVector Dir(-FMath::Sin(YR) * FMath::Cos(PR), -FMath::Sin(PR), FMath::Cos(YR) * FMath::Cos(PR));

	{ // what the crosshair and the spectator view ask for
		const FPick Look = Pick(*Connection, Eye, Dir); const FMCEntityRecord* T = Look.Eid >= 0 ? Connection->EntityStore.Find(Look.Eid) : nullptr;
		GMCHud.TargetEid = Look.Eid; GMCHud.bLivingTarget = T && T->Health() > 0.0f;
	}

	bool bEndAttack = false;
	if (GMCHand.bUsing)
	{
		if (!bUse) // releaseUsingItem
		{
			Connection->SendPlayerAction(6 /* RELEASE_USE_ITEM */, 0, 0, 0, MC264::DIR_DOWN, 0);
			if (FMCItemUse::Of(GMCHand.UseItemId).Use == FMCItemUse::Spyglass && MCHandItem(GMCHand.UseHand).ItemId == GMCHand.UseItemId) MCSoundManager::PlayPlayer(TEXT("item.spyglass.stop_using")); // SpyglassItem.java:43-50
			MCRiptideRelease(this); // releaseUsing prediction before stopUsingItem (MultiPlayerGameMode.java:517-521, LivingEntity.java:3585-3596)
			GMCHand.StopUse();
		}
	}
	else
	{
		for (; AttackClicks > 0 && Act.MissTime <= 0; --AttackClicks) // startAttack
		{
			if (GMCOwnRideHud.bHandsBusy) continue;
			const FMCItemUse U = FMCItemUse::OfSlot(MCHandItem(0));
			if (U.MinCharge > 0.0f && GMCHand.AttackTicker * U.AttackSpeed / 20.0f < U.MinCharge) continue; // cannotAttackWithItem
			if (U.Flags & FMCItemUse::Piercing) // MultiPlayerGameMode.piercingAttack
			{
				Connection->SendPlayerAction(7 /* STAB */, 0, 0, 0, MC264::DIR_DOWN, 0); GMCHand.AttackTicker = 0; GMCHand.Swing(0, U.AttackSwing, U.AttackTicks);
				// Q322 entry 10: piercingAttack :523-530 plays the weapon's optional sound last (PiercingWeapon.makeSound :47-50,
				// level.playSound(causer, causer pos, sound, causer.getSoundSource(), 1.0F, 1.0F)); hit_sound is server-side (:52-55, :85-87).
				const FMCPActComps PC = MCPActScan(MCHandItem(0).Ext.Patch);
				if (PC.bHasPiercing && !PC.PierceSound.IsEmpty()) MCSoundManager::PlayPlayer(PC.PierceSound);
				bEndAttack = true; continue;
			}
			const FPick P = Pick(*Connection, Eye, Dir);
			if (P.Eid >= 0)
			{
				// Q322 entry 5: Minecraft.startAttack :1802-1804 — an ATTACK_RANGE component gates the attack, none passes.
				const FMCHudState::FSlot& AS = MCHandItem(0);
				const FMCPActComps RC = MCPActScan(AS.Ext.Patch);
				float R6[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
				const bool bHasArComp = RC.bHasRange || (FMCItemUse::Of(AS.ItemId).Flags & FMCItemUse::AttackRange) != 0;
				if (RC.bHasRange) for (int32 CI = 0; CI < 6; ++CI) R6[CI] = RC.Range[CI];
				else if (bHasArComp) { R6[0] = 2.0f; R6[1] = 4.5f; R6[2] = 2.0f; R6[3] = 6.5f; R6[4] = 0.125f; R6[5] = 0.5f; } // the item's registered default is not on the wire (PatchedDataComponentMap.asPatch): spear (Item.java:553, MCHud.cpp:1077)
				// AttackRange.isInRange (:104-117) with effectiveMin/Max (:88-102): creative picks the creative fields.
				const double Dist = FVector::Dist(Eye, P.Loc);
				const double Min = (double)(Connection->JoinGameGameType == MC264::GT_CREATIVE ? R6[2] : R6[0]) - R6[4], Max = (double)(Connection->JoinGameGameType == MC264::GT_CREATIVE ? R6[3] : R6[1]) + R6[4];
				if (!bHasArComp || (Dist >= Min && Dist <= Max))
				{
					Connection->SendAttack(P.Eid); GMCHand.AttackTicker = 0; // MultiPlayerGameMode.attack :432-434: SendAttack packet + resetAttackStrengthTicker
					if (Connection->IsInstabuild()) Act.DestroyDelay = 5; // :435-437: instabuild -> destroyDelay = 5
					UE_LOG(LogMCUnreal, Log, TEXT("ATTACK eid=%d type=%s"), P.Eid, *P.Type);
				}
			}
			else if (P.Block.bHit)
			{
				McStartDestroy(P.Block.PosX, P.Block.PosY, P.Block.PosZ, P.Block.Face);
				bEndAttack |= Connection->GetBlockStateAt(P.Block.PosX, P.Block.PosY, P.Block.PosZ) == 0;
			}
			else { if (!Connection->IsInstabuild()) Act.MissTime = 10; GMCHand.ResetAttackStrength(); }
			McSwing();
		}
		for (; UseClicks > 0; --UseClicks) McStartUse(Eye, Dir);
	}
	if (bUse && Act.RightClickDelay == 0 && !GMCHand.bUsing) McStartUse(Eye, Dir);

	// continueAttack (Minecraft.java:1731-1755), called from handleKeybinds only with no screen open (:2112, :1927);
	// Q431 #2: with a screen open the pinned missTime stays 10000 and a release does not reset it to 0.
	if (!bMcScreenOpen)
	{
		if (!bAttack) Act.MissTime = 0;
		if (Act.MissTime <= 0 && !GMCHand.bUsing && !(FMCItemUse::Of(MCHandItem(0).ItemId).Flags & FMCItemUse::Piercing))
		{
			FPick P; if (bAttack && !bEndAttack) P = Pick(*Connection, Eye, Dir);
			if (P.Eid < 0 && P.Block.bHit) { if (McContinueDestroy(P.Block.PosX, P.Block.PosY, P.Block.PosZ, P.Block.Face)) { MCParticles::HitBlock(FIntVector(P.Block.PosX, P.Block.PosY, P.Block.PosZ), P.Block.Face, Connection->GetBlockStateAt(P.Block.PosX, P.Block.PosY, P.Block.PosZ)); McSwing(); } }
			else McStopDestroy();
		}
	}
	McDriveCracks();
}

void AMCUnrealPlayerController::McDriveCracks() // ClientLevel.destroyBlockProgress for the own player
{
	static TWeakObjectPtr<AMCChunkActor> Prev;
	AMCChunkActor* Target = nullptr;
	const int32 Stage = Act.bDestroying && Act.Progress > 0.0f ? FMath::Min(9, (int32)(Act.Progress * 10.0f)) : -1;
	UMCWorldManager* WM = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr;
	if (Stage >= 0 && WM) Target = WM->NeedChunkActor(UMCWorldManager::ChunkKey(Act.X >> 4, Act.Z >> 4));
	if (Prev.Get() && Prev.Get() != Target) Prev->SetDestroyOverlay(false, 0, 0, 0, -1);
	Prev = Target;
	if (Target) Target->SetDestroyOverlay(true, Act.X, Act.Y, Act.Z, Stage);
}

// Q217b: mc.test.pick — the same pickBlockOrEntity the keyPickItem middle mouse runs.
static FAutoConsoleCommandWithWorld GMCPickItemCmd(TEXT("mc.test.pick"), TEXT("mc.test.pick — pick the block/entity under the crosshair (keyPickItem)"),
	FConsoleCommandWithWorldDelegate::CreateStatic([](UWorld* W)
	{
		if (AMCUnrealPlayerController* PC = W ? Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController()) : nullptr) MCPickBlockOrEntity(PC);
	}));

// The USE_COOLDOWN group of an item patch for the slot decorations (MCItemDecor.h). Without a running cooldown nothing is read: this runs for every slot in every frame.
FString MCItemCooldownPatchGroup(const TArray<uint8>& Patch)
{
	return GMCHud.Cooldowns.Cooldowns.Num() ? MCPActScan(Patch).CooldownGroup : FString();
}
