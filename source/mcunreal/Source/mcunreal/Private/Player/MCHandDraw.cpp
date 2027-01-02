// The hands as the player sees them. Everything is placed before the eye: x to the right, y up, z towards the face, in blocks.
#include "Player/MCHand.h"
#include "Entity/MCSkin3D.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntitySignals.h"
#include "Entity/MCGpuModels.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCSpearAnim.h"
#include "Entity/MCVisualCtx.h"
#include "Gui/MCHud.h"
#include "Net/MCConnection.h"
#include "Player/MCCameraFx.h"
#include "Player/MCPhysics.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCLook.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCItemModels.h"
#include "World/MCMapStore.h"
#include "World/MCPackItems.h"

using FStack = FMCHudState::FSlot;
namespace
{
enum { NoSwing, Whack, Stab }; int32 IdOf(const TCHAR* Name) { return MCItemModels::IdOf(Name); }
struct FArc { float Way, Quick, Late, Twice; explicit FArc(float T) : Way(FMath::Sin(T * UE_PI)), Quick(FMath::Sin(FMath::Sqrt(T) * UE_PI)), Late(FMath::Sin(T * T * UE_PI)), Twice(FMath::Sin(FMath::Sqrt(T) * UE_TWO_PI)) {} }; // a swing from 0 to 1: up and down again, the same reached early, late, and there and back
struct FSide { FMCPose P; float S; void Move(double X, double Y, double Z) { P.Translate(S * X, Y, Z); } void Yaw(double D) { P.Deg(YP, S * D); } void Roll(double D) { P.Deg(ZP, S * D); } void Pitch(double D) { P.Deg(XP, D); } }; // the same movement for both hands, mirrored

void Whacked(FSide& H, float T) { const FArc A(T); H.Move(-0.4 * A.Quick, 0.2 * A.Twice, -0.2 * A.Way); H.Yaw(45 - 20 * A.Late); H.Roll(-20 * A.Quick); H.Pitch(-80 * A.Quick); H.Yaw(-45); }
void Ready(FSide& H, float Down) { H.Move(0.56, -0.52 - 0.6 * Down, -0.72); }
void Swings(FSide& H, int32 Kind, float T) { if (Kind == Whack) Whacked(H, T); else if (Kind == Stab) MCSpearAnim::FirstPersonAttack(T, H.P, (int32)H.S); }
struct FAim { double X, Y, Z, Pitch, Yaw; float Back; }; const FAim BowAim = { -0.2785682, 0.18344387, 0.15731531, -13.935, 35.3, 0.04f }, CrossbowAim = { -0.4785682, -0.094387, 0.05731531, -11.935, 65.3, 0.04f }, TridentAim = { -0.5, 0.7, 0.1, -55, 35.3, 0.2f }; // Back: how far it is drawn to the face
void Drawn(FSide& H, const FAim& A, float Force, float Held) // stretched the more the harder one pulls, and trembling
{
	H.Move(A.X, A.Y, A.Z); H.Pitch(A.Pitch); H.Yaw(A.Yaw); H.Roll(-9.785); if (Force > 0.1f) H.P.Translate(0, FMath::Sin((Held - 0.1f) * 1.3f) * (Force - 0.1f) * 0.004f, 0); H.P.Translate(0, 0, Force * A.Back); H.P.Scale(1, 1, 1 + Force * 0.2f); H.Yaw(-45);
}
const mcm::ModelPart* ArmModel(bool bSlim, bool bRight)
{
	static std::unique_ptr<mcm::Model> Bodies[2]; std::unique_ptr<mcm::Model>& Body = Bodies[bSlim]; if (!Body && MCModels_Load()) Body = mcm::MakeModel("PlayerModel", bSlim ? "player_slim#main" : "player#main"); mcm::ModelPart* Arm = Body ? Body->root->Below(bRight ? "right_arm" : "left_arm") : nullptr; if (!Arm) return nullptr; Arm->Rest(); Arm->visible = true; Arm->zRot = bRight ? 0.1f : -0.1f;
	const UMCConnection* C = MCSound_Connection(); const FMCMetaValue* Worn = C ? C->Self.Metadata.Find(MCKey::Avatar::DATA_PLAYER_MODE_CUSTOMISATION) : nullptr; if (mcm::ModelPart* Sleeve = Arm->Below(bRight ? "right_sleeve" : "left_sleeve")) Sleeve->visible = Worn && Worn->IntVal & (bRight ? 8 : 4); return Arm;
}
void Skin(const FMCHand& Of, bool bRight, const FMCPose& P, FMCItemMeshes& Out) { const FMCSkin3D Raised(Of.Skin); if (const mcm::ModelPart* Arm = ArmModel(Of.bSlim, bRight)) MCModel_Emit(*Arm, P, FColor::White, 255, 0, Out.FindOrAdd(Of.Skin)); }
void BareArm(const FMCHand& Of, FSide H, float Down, int32 Kind, float T, FMCItemMeshes& Out)
{
	const FArc A(Kind == Whack ? T : 0); H.Move(0.64 - 0.3 * A.Quick, 0.4 * A.Twice - 0.6 - 0.6 * Down, -0.4 * A.Way - 0.72); H.Yaw(45 + 70 * A.Quick); H.Roll(-20 * A.Late); if (Kind == Stab) MCSpearAnim::FirstPersonAttack(T, H.P, (int32)H.S); H.Move(-1, 3.6, 3.5); H.Roll(120); H.Pitch(200); H.Yaw(-135); H.Move(5.6, 0, 0); Skin(Of, H.S > 0, H.P, Out);
}
void Sheet(FMCPose P, const FStack& Map, const FVector2D& Light, FMCItemMeshes& Out) // the paper of a map, 128 by 128 with a border of seven
{
	constexpr double Size = 0.38 / 128; P.Deg(YP, 180); P.Deg(ZP, 180); P.Translate(-0.19, -0.19, 0); P.Scale(Size, Size, Size); const FMCMap* M = Map.Ext.MapId >= 0 ? MCMap_Find(Map.Ext.MapId) : nullptr; FVector At[4]; FVector2D Uv[4]; for (int32 I = 0; I < 4; ++I) { const bool bRight = I == 1 || I == 2, bLow = I < 2; At[I] = P.Point(bRight ? 135 : -7, bLow ? 135 : -7, 0); Uv[I] = FVector2D(bRight, bLow); }
	MCVis_Quad(Out.FindOrAdd(M ? TEXT("map/map_background_checkerboard") : TEXT("map/map_background")), At, Uv, P.Normal(0, 0, 1), FColor::White, Light, false); if (M) MCMap_Content(*M, P, Light, false, Out);
}
void BigMap(const FMCHand& Of, FMCPose P, const FStack& Map, float Down, float XRot, int32 Kind, float T, const FVector2D& Light, FMCItemMeshes& Out) // in both hands; it comes up when one looks down
{
	const FArc A(T); if (Kind == Whack) P.Translate(0, 0.1 * A.Way, -0.4 * A.Quick); else if (Kind == Stab) MCSpearAnim::FirstPersonAttack(T, P, 1, 0, false); const float Low = (1 - FMath::Cos(FMath::Clamp(1.1f - XRot / 45, 0.0f, 1.0f) * UE_PI)) / 2; P.Translate(0, 0.04 - 1.2 * Down - 0.5 * Low, -0.72); P.Deg(XP, -85 * Low);
	if (!Of.bInvisible) for (const float S : { 1.0f, -1.0f }) { FSide H{ P, S }; H.P.Deg(YP, 182); H.Pitch(45); H.Roll(-41); H.Move(0.3, -1.1, 0.45); Skin(Of, S > 0, H.P, Out); } if (Kind) P.Deg(XP, 20 * A.Quick); P.Scale(2, 2, 2); Sheet(P, Map, Light, Out);
}
void SmallMap(const FMCHand& Of, FSide H, const FStack& Map, float Down, int32 Kind, float T, const FVector2D& Light, FMCItemMeshes& Out)
{
	H.Move(0.125, -0.125, 0); if (!Of.bInvisible) { FSide Arm = H; Arm.Roll(10); BareArm(Of, Arm, Down, Kind, T, Out); } H.Move(0.51, -0.08 - 1.2 * Down, -0.75); if (Kind == Whack) { const FArc A(T); H.Move(-0.5 * A.Quick, 0.4 * A.Twice - 0.3 * A.Quick, -0.3 * A.Way); H.Pitch(-45 * A.Quick); H.Yaw(-30 * A.Quick); } else if (Kind == Stab) MCSpearAnim::FirstPersonAttack(T, H.P, (int32)H.S, -0.3, true); Sheet(H.P, Map, Light, Out);
}
FMCItemTints TintsFor(const FStack& S, bool bUsed) { const auto& E = S.Ext; return MCPackItem_With(MCItemModels::TintsOf(E.Dye, E.bHasPotion, E.PotionColor, E.FireworkExplosion, E.bFoil, E.BannerPatterns, E.BaseColor), S, bUsed); }
}

bool FMCHand::Shows(int32 Hand) const // bows and crossbows need both hands; a spyglass hides them
{
	static const int32 Bow = IdOf(TEXT("bow")), Crossbow = IdOf(TEXT("crossbow")), Spyglass = IdOf(TEXT("spyglass")); const FStack &Mine = MCHandItem(Hand), &Other = MCHandItem(1 - Hand), &Used = MCHandItem(UseHand); auto Loaded = [](const FStack& S) { return S.ItemId == Crossbow && S.Ext.Charged; }; auto Shoots = [](const FStack& S) { return S.ItemId == Bow || S.ItemId == Crossbow; }; if (bUsing && Used.ItemId == Spyglass) return false;
	if (bUsing && Shoots(Used)) return Hand == UseHand; return Hand == 0 || !(bUsing ? UseHand == 0 && Loaded(Mine) : Loaded(Other));
}
void FMCHand::DrawHand(int32 Hand, const FMCPose& Eye, float Partial, float XRot, const FVector2D& Light, FMCItemMeshes& Out) const
{
	const FHeld& Held = Hands[Hand]; const FStack& Item = Held.Item; const bool bRight = (Hand == 0) == (GMCHud.MainArm != 0); FSide H{ Eye, bRight ? 1.0f : -1.0f }; const FMCItemUse How = FMCItemUse::OfSlot(Item); const float Down = (1 - FMath::Lerp(Held.HighWas, Held.High, Partial)) * (Item.ItemId > 0 ? How.SwapScale : 1), T = FMath::Max(SwingHand, 0) == Hand ? SwingAmount(Partial) : 0; const int32 Kind = SwingHand == Hand ? SwingType : NoSwing;
	if (Item.ItemId <= 0) { if (Hand == 0 && !bInvisible) BareArm(*this, H, Down, Kind == Whack ? Whack : NoSwing, T, Out); return; } if (Item.Ext.MapId >= 0) { if (Hand == 0 && Hands[1].Item.ItemId <= 0) BigMap(*this, Eye, Item, Down, XRot, SwingHand >= 0 ? SwingType : NoSwing, T, Light, Out); else SmallMap(*this, H, Item, Down, Kind, T, Light, Out); return; }
	const bool bUsed = bUsing && UseRemaining > 0 && UseHand == Hand; const float Left = UseRemaining - Partial + 1, Since = How.UseTicks - Left; const int32 Way = bUsed ? How.Use : FMCItemUse::None; static const int32 Crossbow = IdOf(TEXT("crossbow"));
	if (Way == FMCItemUse::Eat || Way == FMCItemUse::Drink) // to the mouth, and up and down there
	{
		const float Rest = Left / How.UseTicks, Near = 1 - FMath::Pow(Rest, 27.0f); if (Rest < 0.8f) H.P.Translate(0, FMath::Abs(FMath::Cos(Left / 4 * UE_PI)) * 0.1f, 0); H.Move(0.6 * Near, -0.5 * Near, 0); H.Yaw(90 * Near); H.Pitch(10 * Near); H.Roll(30 * Near);
	}
	Ready(H, Way == FMCItemUse::Spear ? 0 : Down); if (Item.ItemId == Crossbow)
	{
		if (bUsed && !Item.Ext.Charged) Drawn(H, CrossbowAim, FMath::Min(Since / FMath::Max(FMath::FloorToFloat(Item.Ext.CrossbowTime * 20), 1.0f), 1.0f), Since); else { if (Kind == Whack) Whacked(H, T); if (Item.Ext.Charged && T < 0.001f && Hand == 0) { H.Move(-0.641864, 0, 0); H.Yaw(10); } }
	}
	else if (bUsed) switch (Way)
	{
	case FMCItemUse::Block: if (!(How.Flags & FMCItemUse::Shield)) { H.Move(-0.14142136, 0.08, 0.14142136); H.Pitch(-102.25); H.Yaw(13.365); H.Roll(78.05); } break; // a sword held across
	case FMCItemUse::Bow: { const float Force = Since / 20; Drawn(H, BowAim, FMath::Min(Force * (Force + 2) / 3, 1.0f), Since); break; } case FMCItemUse::Trident: Drawn(H, TridentAim, FMath::Min(Since / 10, 1.0f), Since); break;
	case FMCItemUse::Brush: { const float Stroke = 75 * FMath::Cos((Left - FMath::FloorToFloat((float)UseRemaining / 10) * 10) / 5 * UE_PI) - 15; if (bRight) H.P.Translate(-0.25, 0.22, 0.35); else H.P.Translate(0.1, 0.83, 0.35); H.Pitch(-80); H.Yaw(90); H.Pitch(Stroke); if (!bRight) H.P.Translate(-0.3, 0.22, 0.35); break; }
	case FMCItemUse::Bundle: Whacked(H, T); break; case FMCItemUse::Spear: { const UMCConnection* C = MCSound_Connection(); MCSpearAnim::FirstPersonUse(MCEntitySignals::SinceSpearHit(C ? C->JoinGamePlayerId : 0, Partial), H.P, Since, bRight, MCSpear_Of(MCItemModels::NameOf(Item.ItemId))); break; } default: break;
	}
	else if (bAutoSpin) { H.Move(-0.4, 0.8, 0.3); H.Yaw(65); H.Roll(-85); } else Swings(H, Kind, T); // Spin: with a trident through the rain
	const FMCItemTints Tint = TintsFor(Item, bUsed); MCItemModels::Emit(MCItemViewId(Item, bUsed, UsedTicks(), Hand), bRight ? EMCItemContext::FirstPersonRight : EMCItemContext::FirstPersonLeft, H.P, Light, Out, FVector::ZeroVector, 255, &Tint);
}
void FMCHand::Draw(UProceduralMeshComponent* Mesh, float Partial, float XRot, float YRot, const FVector& Cam, const FRotator& Rot, float Fov, float HudFov, const FVector2D& Light, bool bBob)
{
	const FVector Look = FRotator(-XRot, YRot, 0).Vector(), Ahead(-Look.Y, Look.Z, Look.X), Right(-FMath::Cos(FMath::DegreesToRadians((double)YRot)), 0, -FMath::Sin(FMath::DegreesToRadians((double)YRot))), Up = Right ^ Ahead; FMCPose Eye; for (int32 I = 0; I < 3; ++I) { Eye.M[I][0] = Right[I]; Eye.M[I][1] = Up[I]; Eye.M[I][2] = -Ahead[I]; }
	auto Then = [](const FMCPose& A, const FMCPose& B) { FMCPose P = A; for (int32 R = 0; R < 3; ++R) for (int32 C = 0; C < 4; ++C) P.M[R][C] = A.M[R][0] * B.M[0][C] + A.M[R][1] * B.M[1][C] + A.M[R][2] * B.M[2][C] + (C == 3 ? A.M[R][3] : 0); return P; }; const FMCPose Straight = Eye; Eye = Then(Eye, HurtPose);
	if (bBob) { float X, Y, Roll, Pitch; GMCPlayer.ViewBob(Partial, X, Y, Roll, Pitch); Eye.Translate(X, Y, 0); Eye.Deg(ZP, Roll); Eye.Deg(XP, Pitch); } Eye.Deg(XP, (XRot - FMath::Lerp(LagX.Was, LagX.Is, Partial)) / 10); Eye.Deg(YP, (YRot - FMath::Lerp(LagY.Was, LagY.Is, Partial)) / 10);
	FMCItemMeshes Out; MCGpuModels::FellFor = 1ull << 40; for (int32 Hand = 0; Hand < 2; ++Hand) if (Shows(Hand)) DrawHand(Hand, Eye, Partial, XRot, Light, Out); MCGpuModels::FellFor = 0;
	if (Totem.Ticks > 0 && Totem.Item.ItemId > 0) { static FMCCameraFx Fx; const FViewport* V = GEngine && GEngine->GameViewport ? GEngine->GameViewport->Viewport : nullptr; const FIntPoint Size = V ? V->GetSizeXY() : FIntPoint(16, 9); Fx.AspectRatio = Size.Y > 0 ? (float)Size.X / Size.Y : 16 / 9.0f; const FMCItemTints Tint = TintsFor(Totem.Item, false); MCItemModels::Emit(MCItemViewId(Totem.Item, false, 0), EMCItemContext::Fixed, Then(Straight, Fx.ScreenEffectPose(Partial, (float)Totem.Ticks, Totem.OffX, Totem.OffY)), FVector2D(240, 240), Out, FVector::ZeroVector, 255, &Tint); }
	constexpr double Near = 0.2; auto Slope = [](float Degrees) { return FMath::Tan(FMath::DegreesToRadians(Degrees / 2.0)); }; const double Wider = Slope(Fov) / Slope(HudFov); const FRotationMatrix Axes(Rot); const FVector To = Axes.GetUnitAxis(EAxis::X), Side = Axes.GetUnitAxis(EAxis::Y), Above = Axes.GetUnitAxis(EAxis::Z); // the hands have a field of view of their own; small and close, so that no block cuts them
	for (auto& Pair : Out) { FMCModelMesh& M = Pair.Value; if (M.L.Num() != M.P.Num()) M.L.Init(Light, M.P.Num()); for (FVector& P : M.P) { const FVector W(P.X, P.Z, P.Y); FVector E((W | Right) * Wider, (W | Up) * Wider, W | Ahead); if (GMCSpinWarp.bActive) E = GMCSpinWarp.InvWarp.TransformVector(E); P = (Side * E.X + Above * E.Y + To * E.Z) * Near; } }
	if (Mesh->CastShadow) Mesh->SetCastShadow(false); Mesh->SetWorldLocationAndRotation(Cam, FQuat::Identity); const bool bTraced = MCLook_On() && MCGpuModels::On(); if (bTraced) MCGpuModels::Who(1ull << 40, 2); Sections = MCItemModels::Upload(Mesh, Out, Sections, 0, bTraced ? &Cam : nullptr); if (bTraced) MCGpuModels::Who(0);
}
