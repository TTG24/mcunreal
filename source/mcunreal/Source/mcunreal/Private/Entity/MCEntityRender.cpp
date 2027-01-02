#include "Entity/MCEntityRender.h"
#include "Entity/MCCape.h"
#include "Gui/MCProfiler.h"
#include "Entity/MCSkin3D.h"
#include "Algo/Find.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Entity/MCAnimalGear.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCBodyExtras.h"
#include "Entity/MCBodyPose.h"
#include "Entity/MCEntityFlames.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityShadow.h"
#include "Entity/MCGpuModels.h"
#include "Entity/MCHumanoidGear.h"
#include "Entity/MCMobLayers.h"
#include "Entity/MCMobTraits.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCSwirlLayers.h"
#include "Entity/MCVisualCtx.h"
#include "GameFramework/PlayerController.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCLook.h"
#include "Render/MCTextureUtil.h"
#include "Sound/MCSoundLoops.h"

namespace
{
const FMCEntityLook Looks[] = {
#include "Entity/MCEntityLooks.generated.inl"
};
enum EPose { Upright, Gliding, Asleep, Swimming, Spinning, Crouching }; enum { OnBack = 1, InWater = 16, Unseen = 32, OnWings = 128 }; constexpr float Layer = 0.0015f; // how far one skin lies above the next
float Near(float From, float To, float Most) { return To - FMath::Clamp(mcm::WrapDeg(To - From), -Most, Most); } // From, turned until it is at most so far away from To
void Unwind(FMCSlide& S) { while (S.Now - S.Was < -180) S.Was -= 360; while (S.Now - S.Was >= 180) S.Was += 360; } // the short way round
FMCPose Inside(const FMCPose& A, const FMCPose& B) { FMCPose P; for (int32 I = 0; I < 3; ++I) for (int32 J = 0; J < 4; ++J) P.M[I][J] = A.M[I][0] * B.M[0][J] + A.M[I][1] * B.M[1][J] + A.M[I][2] * B.M[2][J] + (J == 3 ? A.M[I][3] : 0); return P; }

FString DyingDragon(float Ticks) // it breaks up: a second picture says which spots go first
{
	static TArray<uint8> Skin, Holes; static int32 W = 0, H = 0, Shown = -1; static const bool bReady = []
	{
		auto Load = [](const TCHAR* Name, int32& X, int32& Y, TArray<uint8>& To) { TArray<uint8> Png; return FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mob/enderdragon") / Name)) && MCDecodePngToBGRA(Png, X, Y, To); }; int32 X = 0, Y = 0; return Load(TEXT("dragon.png"), W, H, Skin) && Load(TEXT("dragon_exploding.png"), X, Y, Holes) && X == W && Y == H;
	}();
	if (!bReady) return TEXT("enderdragon/dragon"); const int32 Solid = FMath::Clamp((int32)((1 - Ticks / 200) * 255), 0, 255);
	if (Shown != Solid) { Shown = Solid; TArray<FColor> Px; Px.Reserve(W * H); for (int32 I = 0; I < W * H * 4; I += 4) Px.Emplace(Skin[I + 2], Skin[I + 1], Skin[I], Solid < Holes[I + 3] ? 0 : Skin[I + 3]); MCWorldTexture_Set(TEXT("mob/enderdragon/dragon_dissolve"), W, H, Px); } return TEXT("enderdragon/dragon_dissolve");
}
}

uint32 MCTrait::Of(const FString& Type)
{
	struct FGroup { uint32 Trait; const TCHAR* Names; }; static const FGroup Groups[] = { { Person, TEXT("player mannequin") }, { Stand, TEXT("armor_stand") }, { Flies, TEXT("parrot bee allay vex ghast happy_ghast") }, { Trader, TEXT("villager wandering_trader") }, { Glows, TEXT("wither magma_cube vex allay blaze") }, { Cube, TEXT("slime magma_cube sulfur_cube") }, { Archer, TEXT("skeleton stray wither_skeleton parched bogged") }, { Raider, TEXT("pillager vindicator evoker illusioner") },
		{ OneWeapon, TEXT("zombie husk drowned frostbite zombie_villager giant zombified_piglin") }, { Armed, TEXT("player mannequin armor_stand giant zombie husk drowned frostbite zombie_villager piglin piglin_brute zombified_piglin skeleton stray wither_skeleton parched bogged") },
		{ Dressed, TEXT("player mannequin armor_stand giant zombie husk drowned frostbite zombie_villager piglin piglin_brute zombified_piglin skeleton stray wither_skeleton parched bogged copper_golem villager wandering_trader pillager vindicator evoker illusioner vex allay") },
		{ Harnessed, TEXT("horse skeleton_horse zombie_horse donkey mule camel camel_husk pig strider llama trader_llama wolf nautilus zombie_nautilus happy_ghast") } };
	static const TMap<FString, uint32> All = [] { TMap<FString, uint32> M; for (const FGroup& G : Groups) { TArray<FString> A; FString(G.Names).ParseIntoArray(A, TEXT(" ")); for (const FString& N : A) M.FindOrAdd(N) |= G.Trait; } return M; }(); const uint32 T = All.FindRef(Type); return T & (Person | Stand) ? T : T | Mob;
}

FString MCEntity_DefaultSkin(const FGuid& Id) // of a player without a skin: one of eighteen, the same on every client
{
	static const TCHAR* const Names[] = { TEXT("alex"), TEXT("ari"), TEXT("efe"), TEXT("kai"), TEXT("makena"), TEXT("noor"), TEXT("steve"), TEXT("sunny"), TEXT("zuri") }; const int32 Hash = (int32)(Id.A ^ Id.B ^ Id.C ^ Id.D), K = (Hash % 18 + 18) % 18; return FString::Printf(TEXT("player/%s/%s"), K < 9 ? TEXT("slim") : TEXT("wide"), Names[K % 9]);
}

TUniquePtr<FMCLivingVisual> FMCLivingVisual::Create(const FString& InType)
{
	const FString Name = InType.Replace(TEXT("minecraft:"), TEXT("")); const FMCEntityLook* L = Algo::FindByPredicate(Looks, [&Name](const FMCEntityLook& E) { return Name == E.Type; }); if (!L || !MCModels_Load()) return nullptr;
	TUniquePtr<FMCLivingVisual> V = MakeUnique<FMCLivingVisual>(); V->Adult = mcm::MakeModel(L->Model, L->Layer); if (!V->Adult) { UE_LOG(LogMCUnreal, Warning, TEXT("MOBS: %s: no model %hs on %hs"), *Name, L->Model, L->Layer); return nullptr; }
	if (L->BabyModel[0]) V->Baby = mcm::MakeModel(L->BabyModel, L->BabyLayer); V->Type = Name; V->Look = L; V->Traits = MCTrait::Of(Name); V->ShadowRadius = L->Shadow; V->State = MCMobState_Make(Name); return V;
}
mcm::Model* FMCLivingVisual::Extra(const char* Kind, const FString& Of) { TUniquePtr<std::unique_ptr<mcm::Model>>& M = Extras.FindOrAdd(FString(Kind) + Of); if (!M) M = MakeUnique<std::unique_ptr<mcm::Model>>(mcm::MakeModel(Kind, TCHAR_TO_UTF8(*Of))); return M->get(); }
mcm::Model* FMCLivingVisual::Mine(const char* Kind, const char* Of) { const FString L(Of); return Extra(Kind, bSlim && L.StartsWith(TEXT("player#")) && FString(Kind) == TEXT("PlayerModel") ? TEXT("player_slim") + L.Mid(6) : L); }

// ---- every tick: the body follows the movement
void FMCLivingVisual::TickSwing(const FMCEntityRecord& R)
{
	if (R.SwingSerial != SwingSeen) { SwingSeen = R.SwingSerial; if (!bSwings || SwingAt <= 0 || SwingAt > SwingFor / 2) { if (!bSwings || SwingHand != R.SwingHand || SwingKind != R.SwingType || SwingFor != R.SwingTicks) Swing.Now = 0; bSwings = true; SwingHand = R.SwingHand; SwingKind = R.SwingType; SwingFor = R.SwingTicks; SwingAt = 0; } } // a blow can start anew after half of the last one
	Swing.To(!bSwings ? 0 : SwingFor > 0 ? FMath::Min((float)SwingAt / SwingFor, 1.0f) : Swing.Now); if (bSwings && SwingAt++ > SwingFor) { bSwings = false; Swing.Now = 0; }
}

void FMCLivingVisual::TickTurn(const FVector& Moved, float Yaw)
{
	const double Flat = Moved.X * Moved.X + Moved.Z * Moved.Z; const float Look_ = Rec.HeadYaw; Head.To(Look_); Body.To(Body.Now); if (Age == 1) { Head.Was = Steady = Look_; Body.Now = Body.Was = Yaw; }
	if (Is(MCTrait::Stand)) { Body.Now = Body.Was = Head.Now = Head.Was = Yaw; return; } if (State && State->Holds(Rec)) { Unwind(Body); Unwind(Head); return; }
	if (Is(MCTrait::Mob)) // it looks around first, the body follows after a while; walking it goes straight ahead
	{
		constexpr float Neck = 75; if (Flat > 2.5e-7) { Body.Now = Yaw; Steady = Head.Now = Near(Look_, Yaw, Neck); Still = 0; } else if (FMath::Abs(Look_ - Steady) > 15) { Steady = Look_; Still = 0; Body.Now = Near(Body.Now, Look_, Neck); } else if (++Still > 10) Body.Now = Near(Body.Now, Look_, Neck * (1 - FMath::Min((Still - 10) / 10.0f, 1.0f)));
	}
	else // a player: the body turns to where it goes, also backwards, and to a blow; the neck gives 50 degrees
	{
		float To = Body.Now; if (Flat > 0.0025) { To = (float)FMath::RadiansToDegrees(FMath::Atan2(Moved.Z, Moved.X)) - 90; const float Off = FMath::Abs(mcm::WrapDeg(Yaw) - To); if (Off > 95 && Off < 265) To -= 180; } if (Swing.Now > 0) To = Yaw;
		Body.Now += mcm::WrapDeg(To - Body.Now) * 0.3f; const float Neck = mcm::WrapDeg(Yaw - Body.Now); Body.Now += Neck - FMath::Clamp(Neck, -50.0f, 50.0f);
	}
	Unwind(Body); Unwind(Head);
}

void FMCLivingVisual::TickWalk(const FMCEntityRecord& R, const FVector& Moved)
{
	const bool bYoung = Baby && Int(Type == TEXT("piglin") ? MCKey::Piglin::DATA_BABY_ID : MCKey::AgeableMob::DATA_BABY_ID); struct FGait { float Speed = 4, Most = 1, Follow = 0.4f; }; FGait G; const bool bCamel = Type.StartsWith(TEXT("camel")), bCreaks = Type == TEXT("creaking"); if (bCamel) G = { 6, 1, 0.2f }; else if (Type == TEXT("frog")) G.Speed = 25; else if (bCreaks) G = { 25, 3, 0.4f };
	const float Way = (float)(Is(MCTrait::Flies) ? Moved.Size() : FVector2D(Moved.X, Moved.Z).Size()); const bool bStands = (State && State->Stands()) || (bCamel && Int(MCKey::Entity::DATA_POSE) != Upright); Pace.To(FMath::Lerp(Pace.Now, bStands ? 0 : FMath::Min(Way * G.Speed, G.Most), G.Follow)); Walked += Pace.Now * (bYoung && !bCreaks ? 3 : 1);
	if (R.Vehicle || Dying) { Pace = FMCSlide(); Walked = 0; } R.WalkPos = Walked; R.WalkSpeed = Pace.Now; if (R.HurtTime == 10 && Hurt < 9) Pace.Now = 1.5f; Hurt = R.HurtTime; // a blow makes it stumble
}

void FMCLivingVisual::Tick(const FMCEntityRecord& R)
{
	Rec = R; ++Age; TickSwing(R); const bool bNow = Int(MCKey::LivingEntity::DATA_LIVING_ENTITY_FLAGS) & 1; Used = bNow && bUses ? Used + 1 : 0; bUses = bNow;
	PosO = Pos; Pos = R.GetRenderPos(); Tilt.To(R.GetRenderPitch()); if (Age == 1) { PosO = Pos; Tilt.Was = Tilt.Now; } Unwind(Tilt); const FVector Moved = Pos - PosO;
	if (Is(MCTrait::Person))
	{
		const FMCMetaValue* V = Type == TEXT("mannequin") ? Rec.Metadata.Find(MCKey::Mannequin::DATA_PROFILE) : nullptr; PlayerSkin = Type == TEXT("player") ? MCSkin_OfPlayer(Rec.Uuid) : MCSkin_OfProfile(V && V->Profile ? *V->Profile : FMCProfile()); if (PlayerSkin.bSlim != bSlim) { bSlim = PlayerSkin.bSlim; Adult = mcm::MakeModel("PlayerModel", bSlim ? "player_slim#main" : "player#main"); }
	}
	TickTurn(Moved, R.GetRenderYaw()); R.BodyYaw = Body.Now; R.bBodyYaw = true; TickWalk(R, Moved);
	const FMCMetaValue* Health = Rec.Metadata.Find(MCKey::LivingEntity::DATA_HEALTH_ID); Dying = Health && Health->Floats.Num() && Health->Floats[0] <= 0 && !Is(MCTrait::Stand) ? FMath::Min(Dying + 1, 20) : 0;
	const int32 Pose = Int(MCKey::Entity::DATA_POSE), Flags = Int(MCKey::Entity::DATA_SHARED_FLAGS_ID); bSwims = Type == TEXT("drowned") ? Flags & InWater && !R.Vehicle : Pose == Swimming || (Pose == Gliding && !(Flags & OnWings)); Swim.By(bSwims ? 0.09f : -0.09f); if (State) State->Tick(R, Type, R.bOnGround, Moved, Pace.Now);
}

// ---- how it is right now, between two ticks
void FMCLivingVisual::Show(float Pt, mcm::RenderState& S)
{
	const int32 Flags = Int(MCKey::Entity::DATA_SHARED_FLAGS_ID); S.ageInTicks = Age + Pt; S.partialTicks = Pt; S.isBaby = Baby && Int(Type == TEXT("piglin") ? MCKey::Piglin::DATA_BABY_ID : MCKey::AgeableMob::DATA_BABY_ID); S.ageScale = S.isBaby ? 0.5f : 1; S.scale = Rec.Scale(); S.mainArm = 1;
	S.bodyRot = mcm::MixDeg(Pt, Body.Was, Body.Now); S.yRot = mcm::WrapDeg(mcm::MixDeg(Pt, Head.Was, Head.Now) - S.bodyRot); S.xRot = Tilt.At(Pt); S.isUpsideDown = MCBody_IsUpsideDown(Type, Rec); if (S.isUpsideDown) { S.xRot = -S.xRot; S.yRot = -S.yRot; }
	S.pose = Int(MCKey::Entity::DATA_POSE); S.isCrouching = S.pose == Crouching; S.isInvisible = (Flags & Unseen) != 0; S.isFallFlying = (Flags & OnWings) != 0; S.swimAmount = Swim.At(Pt); S.isAutoSpinAttack = (Int(MCKey::LivingEntity::DATA_LIVING_ENTITY_FLAGS) & 4) != 0; S.isFullyFrozen = Int(MCKey::Entity::DATA_TICKS_FROZEN) >= 140;
	S.bedOrientation = MCBody_BedOrientation(Rec); if (S.bedOrientation) { const FMCBabyDims* Small = S.isBaby ? MCBabyDims_Find(Type) : nullptr; S.eyeHeight = (Small ? Small->EyeHeight : 1.62f) * S.scale; }
	if (!Dying) { S.walkAnimationPos = Walked - Pace.Now * (S.isBaby ? 3 : 1) * (1 - Pt); S.walkAnimationSpeed = FMath::Min(Pace.At(Pt), 1.0f); } S.deathTime = Dying ? Dying + Pt : 0; S.hasRedOverlay = Dying || Hurt > 0; S.isAggressive = Is(MCTrait::Mob) && (Int(MCKey::Mob::DATA_MOB_FLAGS_ID) & 4); S.bodyItemEmpty = Rec.Equip[6].IsEmpty();
	const float Ahead = Swing.Now - Swing.Was; S.swingAnimation = Swing.Was + (Ahead < 0 ? Ahead + 1 : Ahead) * Pt; if (bSwings) { S.swingHand = SwingHand; S.swingType = SwingKind; } ShowArms(Pt, S); if (State) State->Extract(Type, Pt, S.ageInTicks, S);
}

int32 FMCLivingVisual::Copies(const mcm::RenderState& S) const { return S.isInvisible && Type == TEXT("illusioner") ? 4 : 1; }
void FMCLivingVisual::EachCopy(const mcm::RenderState& S, float Pt, TFunctionRef<void(const FMCPose&)> Do) const // an unseen illusioner shows four pictures of itself, which float
{
	const int32 N = Copies(S); for (int32 I = 0; I < N; ++I) { FMCPose P; if (N > 1) { const FVector O = Rec.Illusions ? Rec.Illusions->At(I, Pt) : FVector::ZeroVector; auto Bob = [&](float Speed, double Far) { return FMath::Cos(I + S.ageInTicks * Speed) * Far; }; P.Translate(O.X + Bob(0.5f, 0.025), O.Y + Bob(0.75f, 0.0125), O.Z + Bob(0.7f, 0.025)); } MCBody_Pose(Type, S, Rec, P); Do(P); }
}

// ---- body, what lies over it, and what it wears
void FMCLivingVisual::Emit(const mcm::RenderState& S, const FMCPose& P, FVector2D Light, FSink Draw, FMCItemMeshes& Gear)
{
	mcm::Model* Self = Shape(S.isBaby); if (!Self) return; const FVector2D Full(240, 240); FMCVisualCtx Now; Now.R = &Rec; Now.Type = Type; const bool bDragon = Type == TEXT("ender_dragon"), bMirror = Type == TEXT("illusioner");
	if (Is(MCTrait::Glows) || MCFlame_IsBurning(Now)) Light.X = 240; else if (Type == TEXT("glow_squid")) Light.X = FMath::Max(Light.X, 16.0 * (int32)(15 * FMath::Clamp(1 - Int(MCKey::GlowSquid::DATA_DARK_TICKS_REMAINING) / 10.0f, 0.0f, 1.0f))); if (bMirror) if (mcm::ModelPart* Hat = Self->root->Below("hat")) Hat->visible = true;
	const bool bFlash = Type == TEXT("creeper") && (int32)(S.swelling * 10) % 2; const uint8 Overlay = S.hasRedOverlay ? 179 : bFlash ? (uint8)(FMath::Clamp(S.swelling, 0.5f, 1.0f) * 15) : 255; FColor Tint = FColor::White; if (Type == TEXT("tropical_fish")) Tint = GMCDye[Int(MCKey::TropicalFish::DATA_ID_TYPE_VARIANT) >> 16 & 15]; else if (Type == TEXT("wolf")) { const uint8 Wet = (uint8)(S.wetShade * 255); Tint = FColor(Wet, Wet, Wet); }
	const bool bBreaks = bDragon && S.deathTime > 0; if (S.isInvisible && !bMirror) Self->Animate(S); else if (bBreaks) Draw(*Self, DyingDragon(S.deathTime), FColor::White, false, Light, 255); else Draw(*Self, Skin(S), Tint, Type == TEXT("sulfur_cube"), Light, Overlay);
	TArray<FLayer> Over; Layers(S, Over); for (const FLayer& L : Over) if (L.Model && (!S.isInvisible || L.bGlows)) Draw(*L.Model, L.Texture, L.Tint, L.bClear, L.bGlows ? Full : Light, Overlay); if (bDragon) Draw(*Self, TEXT("enderdragon/dragon_eyes"), FColor::White, false, Full, 255);
	auto Other = [this](const char* Kind, const char* Of) { return Mine(Kind, Of); }; const FMCGearCtx C = { Type, S, Self, P, Rec.Equip, Light, Overlay, Other, &PlayerSkin }; if (Is(MCTrait::Dressed)) MCGear_Humanoid(C, Gear); else if (Is(MCTrait::Harnessed)) MCGear_Animal(C, Rec, Gear); MCGear_Swirl(C, Gear); MCGear_MobLayers(C, Rec, Gear); MCGear_BodyExtras(C, Rec, Gear);
}

FVector FMCLivingVisual::Render(UProceduralMeshComponent* Mesh, float Pt, const FVector2D& Light, FMCItemMeshes* Flames)
{
	FMCZone Zr(TEXT("render")); mcm::RenderState S; { FMCZone Z(TEXT("show")); Show(Pt, S); } const UMCConnection* C = MCSound_Connection(); FVector At = Place(Pt) + MCBody_Offset(Type, S, Rec); if (Rec.Vehicle && C) At += C->EntityStore.CartOffset(Rec.Vehicle, Pt); const FVector There = FVector(At.X, At.Z, At.Y) * 100; const bool bGpu = MCGpuModels::On() && !Mesh->bRenderCustomDepth; int32 Section = 0, Skins = 0; FMCItemMeshes Meshes; const bool bPerson = Is(MCTrait::Person); const APlayerController* Watcher = Mesh->GetWorld() ? Mesh->GetWorld()->GetFirstPlayerController() : nullptr; const bool bClose = !Watcher || !Watcher->PlayerCameraManager || FVector::DistSquared(There, Watcher->PlayerCameraManager->GetCameraLocation()) < 2400.0 * 2400.0; // raised pixels of a skin: nobody sees them further away
	{ FMCZone Ze(TEXT("emit")); const FMCCapeScope Here(Mesh->GetWorld(), At); EachCopy(S, Pt, [&](const FMCPose& P)
	{
		Emit(S, P, Light, [&](mcm::Model& M, const FString& Texture, const FColor& Tint, bool bClear, const FVector2D& Lit, uint8 Overlay)
		{
			UMaterialInterface* Mat; { FMCZone Z(TEXT("material")); Mat = MCMob_Material(Texture, bClear); } if (!Mat) return; const FMCSkin3D Raised(bPerson ? TEXT("mob/") + Texture : FString(), bClose); { FMCZone Z(TEXT("animate")); M.Animate(S); } FMCZone Zm(TEXT("model")); const double Lift = Skins++ * Layer; if (bGpu && !bClear) return MCGpuModels::Model(*M.root, P, Tint, Overlay, Lift, Lit, Mat, There);
			FMCModelMesh O; MCModel_Emit(*M.root, P, Tint, Overlay, Lift, O); if (!O.P.Num()) return; TArray<FVector2D> Lights; Lights.Init(Lit, O.P.Num()); Mesh->CreateMeshSection(Section, O.P, O.T, O.N, O.UV, Lights, {}, {}, O.C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(Section++, MCLook_For(Mat, true));
		}, Meshes);
	}); }
	UWorld* World = Mesh->GetWorld(); const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr; if (const APlayerCameraManager* Camera = Player ? Player->PlayerCameraManager : nullptr)
	{
		const FVector Eye = Camera->GetCameraLocation() / 100; if (ShadowRadius > 0 && !S.isInvisible) { FMCZone Z(TEXT("shadow")); const float Size = Is(MCTrait::Cube) ? (float)FMath::Max(1, Int(MCKey::AbstractCubeMob::ID_SIZE, 1)) : Type == TEXT("pufferfish") ? (float)Int(MCKey::Pufferfish::PUFF_STATE) : S.scale * (S.isBaby ? MCBabyDims_AgeScale(Type) : 1); MCEntityShadow_Draw(World, At, FVector(Eye.X, Eye.Z, Eye.Y), MCEntityShadow_Radius(Type, S.isBaby, Size), 1, Meshes.FindOrAdd(TEXT("misc/shadow|a"))); }
		FMCVisualCtx Now; Now.R = &Rec; Now.Type = Type; Now.At = At; Now.Age = S.ageInTicks; Now.Partial = Pt; if (MCFlame_Display(Now)) { const FVector2f Box = MCEntity_Box(Rec); MCFlame_Emit(Now, Box.X, Box.Y, Camera->GetCameraRotation().Yaw - 90, Flames ? *Flames : Meshes); }
	}
	FMCZone Zu(TEXT("upload")); Sections = MCItemModels::Upload(Mesh, Meshes, Sections, Section, bGpu ? &There : nullptr); return At;
}

bool FMCLivingVisual::EmitTo(const FMCPose& Outer, float Pt, const FVector2D& Light, FMCItemMeshes& Out, const float* Portrait)
{
	mcm::RenderState S; Show(Pt, S); if (Portrait) { S.bodyRot = Portrait[0]; S.yRot = Portrait[1]; S.xRot = Portrait[2]; S.scale = 1; } int32 Skins = 0;
	EachCopy(S, Pt, [&](const FMCPose& Inner)
	{
		const FMCPose P = Inside(Outer, Inner); Emit(S, P, Light, [&](mcm::Model& M, const FString& Texture, const FColor& Tint, bool bClear, const FVector2D& Lit, uint8 Overlay)
		{
			const FMCSkin3D Raised(TEXT("mob/") + Texture, Portrait != nullptr); M.Animate(S); FMCModelMesh& To = Out.FindOrAdd(TEXT("mob/") + Texture + (bClear ? TEXT("|t") : TEXT(""))); MCModel_Emit(*M.root, P, Tint, Overlay, Skins++ * Layer, To); while (To.L.Num() < To.P.Num()) To.L.Add(Lit);
		}, Out);
	}); return true;
}
