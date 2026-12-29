#include "Entity/MCEntityTrails.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityPick.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEyeHeight.h"
#include "Entity/MCProjectileMotion.h"
#include "MCUltra.h"
#include "Net/MCConnection.h"
#include "Player/MCActions.h"
#include "Player/MCPhysics.h"
#include "World/MCClimate.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "World/MCEnvironment.h"
#include "World/MCParticles.h"
using namespace MCDice;

namespace
{
using V3 = FVector; const V3 None = V3::ZeroVector;
struct FBody // the entity as the trails see it
{
	const FMCEntityRecord& E; UMCConnection& C; FMCTrailMemory& M; V3 P, Old, V; float W, H; bool bWater, bUnder; double Surface;
	int32 Int(int32 Key, int32 Def = 0) const { const FMCMetaValue* X = E.Metadata.Find(Key); return X ? X->IntVal : Def; }
	float Num(int32 Key, float Def) const { const FMCMetaValue* X = E.Metadata.Find(Key); return X && X->Floats.Num() ? X->Floats[0] : Def; }
	bool Heard(uint8 Event) const { return E.Events.Contains(Event); }
	V3 Any(float Wide = 1) const { return P + V3(Swing(W * Wide / 2), Range(0, H), Swing(W * Wide / 2)); } // somewhere in its box
	float BodyYaw() const { return FMath::DegreesToRadians(E.bBodyYaw ? E.BodyYaw : E.GetRenderYaw()); } double Eye() const { return P.Y + MCEntity_EyeHeight(E); }
	void Watch(int32 Now) const { if (Now != M.Phase) { M.Phase = Now; M.PhaseAge = 0; } else ++M.PhaseAge; }
};
V3 Ahead(float Yaw, float Pitch) { const float Y = FMath::DegreesToRadians(Yaw), X = FMath::DegreesToRadians(Pitch); return V3(-FMath::Sin(Y) * FMath::Cos(X), -FMath::Sin(X), FMath::Cos(Y) * FMath::Cos(X)); }
V3 LookBefore(const FMCEntityRecord& E) { return E.bHasOld ? Ahead(E.HeadYawO, E.PitchO) : Ahead(E.HeadYaw, E.Pitch); } // where it looked a tick ago
void Put(const TCHAR* Kind, const V3& P, const V3& V = V3::ZeroVector) { MCParticles::Add(FMCMoteSpec(Kind), P, V); }
void Swirl(const V3& P, FLinearColor Color) { FMCMoteSpec S(TEXT("entity_effect")); S.Color = (int32)Color.ToFColor(false).ToPackedARGB(); MCParticles::Add(S, P); }
void Dirt(uint32 State, const V3& P, const V3& V, int32 N = 1) { if (!State || MCMoteWorld::Unseen(State)) return; FMCMoteSpec S(TEXT("block")); S.State = State; while (N-- > 0) MCParticles::Add(S, P, V); }
template <class F> void Times(int32 N, F Do) { for (int32 I = 0; I < N; ++I) Do(I); }

uint32 Ground(const FBody& B) // what it stands on: right below, or the closest solid block under its edge
{
	const uint32 Below = MCMoteWorld::State(B.P - V3(0, 1e-5, 0)); const FMCPhysicsData& D = FMCPhysicsData::Get(); auto Solid = [&](uint32 S) { return !D.Shape(D.State(S).Collision).IsEmpty(); }; if (!B.E.bOnGround || Solid(Below)) return Below;
	uint32 Best = Below; double Near = MAX_dbl; const int32 Y = FMath::FloorToInt32(B.P.Y - 1e-5); for (int32 X = FMath::FloorToInt32(B.P.X - B.W / 2); X <= FMath::FloorToInt32(B.P.X + B.W / 2); ++X) for (int32 Z = FMath::FloorToInt32(B.P.Z - B.W / 2); Z <= FMath::FloorToInt32(B.P.Z + B.W / 2); ++Z)
	{
		const uint32 S = B.C.GetBlockStateAt(X, Y, Z); const double D2 = FMath::Square(X + 0.5 - B.P.X) + FMath::Square(Z + 0.5 - B.P.Z); if (D2 < Near && Solid(S)) { Near = D2; Best = S; }
	}
	return Best;
}
bool Steered(const FBody& B) // a player's vehicle: the server does not know its speed
{
	if (!B.E.Passengers.Num()) return false; const int32 First = B.E.Passengers[0]; const FMCEntityRecord* R = B.C.EntityStore.Find(First); const bool bPlayer = First == B.C.EntityStore.PlayerEid || (R && R->TypeName.EndsWith(TEXT("player")));
	return B.E.TypeName.EndsWith(TEXT("boat")) || B.E.TypeName.EndsWith(TEXT("raft")) ? bPlayer || (R && R->IsLiving()) : B.E.IsLiving() && bPlayer && !B.E.Equip[7].IsEmpty();
}
void Plunge(const FBody& B) // it falls into the water
{
	const V3 V = Steered(B) ? None : B.V; auto At = [&] { return V3(B.P.X + Swing(B.W), B.Surface, B.P.Z + Swing(B.W)); }; Times(FMath::CeilToInt32(1 + B.W * 20), [&](int32) { Put(TEXT("bubble"), At(), V - V3(0, Unit() * 0.2, 0)); Put(TEXT("splash"), At(), V); });
}
void Wake(const FBody& B, float Back) { if (B.bWater) Times(4, [&](int32) { Put(TEXT("bubble"), B.Old - B.V * Back, B.V); }); } // of what flies through water

// ---- things that fly ----
void Arrow(FBody& B, bool bSpectral)
{
	const int32 Flags = B.Int(MCKey::AbstractArrow::ID_FLAGS); const bool bStuck = B.Int(MCKey::AbstractArrow::IN_GROUND) != 0; B.M.Count = bStuck && !(Flags & 2) ? B.M.Count + 1 : 0;
	if (!B.M.Count) { Wake(B, 0.25f); if (Flags & 1) Times(4, [&](int32 I) { Put(TEXT("crit"), B.Old + B.V * I / 4, V3(0, 0.2, 0) - B.V); }); }
	if (bSpectral) { if (!bStuck) Put(TEXT("effect"), B.P); return; }
	if (const int32 Tip = B.Int(MCKey::Arrow::ID_EFFECT_COLOR, -1); Tip != -1) { FMCMoteSpec S(TEXT("entity_effect")); S.Color = Tip | 255 << 24; Times(bStuck ? B.M.Count % 5 == 0 : 2, [&](int32) { MCParticles::Add(S, B.Any()); }); }
}
void EnderEye(FBody& B) { if (B.bWater) Wake(B, -0.75f); else Put(TEXT("portal"), B.Old + B.V * 0.75 + V3(Swing(0.3f), -0.5, Swing(0.3f)), B.V); }
void Cloud(FBody& B) // of a lingering potion or the dragon's breath: small and lazy until it opens
{
	const bool bWaits = B.Int(MCKey::AreaEffectCloud::DATA_WAITING) != 0; if (bWaits && Coin()) return; const float Wide = bWaits ? 0.2f : B.Num(MCKey::AreaEffectCloud::DATA_RADIUS, 3); static const FMCMoteSpec Clear(TEXT("entity_effect"));
	const FMCMetaValue* Kind = B.E.Metadata.Find(MCKey::AreaEffectCloud::DATA_PARTICLE); const FMCMoteSpec S = Kind && Kind->Particles && Kind->Particles->Num() ? (*Kind->Particles)[0] : Clear; const bool bSwirl = S.Type == Clear.Type;
	Times(bWaits ? 2 : FMath::CeilToInt32(UE_PI * Wide * Wide), [&](int32) { const float A = Unit() * UE_TWO_PI, Far = FMath::Sqrt(Unit()) * Wide; MCParticles::Add(bSwirl && bWaits && Coin() ? Clear : S, B.P + V3(FMath::Cos(A) * Far, 0, FMath::Sin(A) * Far), bSwirl || bWaits ? None : V3(Swing(0.075f), 0.01, Swing(0.075f)), false, true); });
}
void Fangs(FBody& B) { if (B.Heard(4)) B.M.bBegan = true; if (B.M.bBegan && ++B.M.Count == 8) Times(12, [&](int32) { Put(TEXT("crit"), V3(B.P.X, B.P.Y + Range(1.05f, 2.05f), B.P.Z) + V3(Swing(B.W / 2), 0, Swing(B.W / 2)), V3(Swing(0.3f), Range(0.3f, 0.6f), Swing(0.3f))); }); }
void Boat(FBody& B) // over a column of bubbles
{
	if (B.bUnder) return; const FMCPhysicsData& D = FMCPhysicsData::Get(); const V3 Lo = B.P - V3(B.W / 2, 0, B.W / 2) + 1e-5, Hi = B.P + V3(B.W / 2, B.H, B.W / 2) - 1e-5;
	for (int32 X = FMath::FloorToInt32(Lo.X); X <= FMath::FloorToInt32(Hi.X); ++X) for (int32 Y = FMath::FloorToInt32(Lo.Y); Y <= FMath::FloorToInt32(Hi.Y); ++Y) for (int32 Z = FMath::FloorToInt32(Lo.Z); Z <= FMath::FloorToInt32(Hi.Z); ++Z)
	{
		const uint8 K = D.State(B.C.GetBlockStateAt(X, Y, Z)).Special; if (K != MCSP_BUBBLE_UP && K != MCSP_BUBBLE_DOWN) continue; const FMCPhysState& Over = D.State(B.C.GetBlockStateAt(X, Y + 1, Z)); if (Over.Fluid || !D.Shape(Over.Collision).IsEmpty() || Unit() > 0.02f) continue;
		MCSoundManager::Play(TEXT("entity.generic.splash"), EMCSoundSource::Neutral, B.P, 1, Range(0.8f, 1.2f)); Put(TEXT("splash"), B.P + V3(Unit(), 0.7, Unit()));
	}
}

// ---- bosses ----
V3 DragonAhead(const FBody& B, int32 Phase, bool bSits)
{
	float Pitch = B.E.GetRenderPitch(); if (bSits) Pitch = -45; else if (Phase == 3 || Phase == 4) // on its way to the portal it looks at it
	{
		const FMCChunk* Ch = B.C.Chunks.Find(0); int32 Top = Ch ? Ch->GetHeightmap(5, 0, 0) : INDEX_NONE; if (Top == INDEX_NONE) Top = FMCEnvironment::Get().MinY(); Pitch = -45 / (float)FMath::Max(FVector::Dist(B.P, V3(0.5, Top + 0.5, 0.5)) / 4, 1.0);
	}
	return Ahead(B.E.GetRenderYaw(), Pitch);
}
void Breath(const FBody& B, const V3& Look, int32 Each, TFunctionRef<V3(const V3&, int32)> Speed) // a fan of flames before its head
{
	const FVector* Parts = MCEntityPick::DragonAt(B.E.Eid); const V3 Mouth = (Parts ? Parts[0] : B.P) + V3(0, 0.5, 0);
	Times(8, [&](int32 I) { const V3 Way = FQuat(FVector::YAxisVector, UE_PI * (I / 16.0 - 0.25)).RotateVector(Look), P = Mouth + V3(Bell(), Bell(), Bell()) / 2; Times(Each, [&](int32 J) { Put(TEXT("dragon_breath"), P, Speed(Way, J)); }); });
}
void Dragon(FBody& B)
{
	enum { Landing = 3, Flaming = 5, Scanning = 6, Roaring = 7, Dying = 9, Hovering = 10 }; const int32 Phase = B.Int(MCKey::EnderDragon::DATA_PHASE, Hovering); B.Watch(Phase); const bool bSits = Phase >= Flaming && Phase <= Roaring || Phase == Hovering, bDead = B.E.Health() <= 0;
	auto Blast = [&](const TCHAR* Kind) { Put(Kind, B.P + V3(Swing(4), 2 + Swing(2), Swing(4))); };
	if (bDead) { ++B.M.Count; if (!MCUltra_On()) { Blast(TEXT("explosion")); if (B.M.Count >= 180 && B.M.Count <= 200) Blast(TEXT("explosion_emitter")); } }
	else if (Phase == Dying) { if (B.M.PhaseAge % 10 == 0) Blast(TEXT("explosion_emitter")); }
	else if (Phase == Landing) { const V3 V = B.V; Breath(B, DragonAhead(B, Phase, bSits), 1, [V](const V3& L, int32) { return V - L * V3(0.08, 0.3, 0.08); }); }
	else if (Phase == Flaming && B.M.PhaseAge < 9 && (B.M.PhaseAge & 1)) Breath(B, DragonAhead(B, Phase, bSits), 6, [](const V3& L, int32 J) { return -L * V3(0.08 * J, 0.6, 0.08 * J); });
	MCEntityPick::DragonTick(B.E, bSits);
}
void Wither(FBody& B)
{
	const float S = B.E.Scale(), Yaw = B.BodyYaw(); const bool bHalf = B.E.Health() <= B.E.AttrOr(23, 300.0) / 2;
	Times(3, [&](int32 I) { const float A = Yaw + UE_PI * (I - 1); const V3 Head = B.P + (I ? V3(FMath::Cos(A) * 1.3, 2.2, FMath::Sin(A) * 1.3) : V3(0, 3, 0)) * S; auto By = [&] { return Head + V3(Bell(), Bell(), Bell()) * 0.3 * S; }; Put(TEXT("smoke"), By()); if (bHalf && Int(0, 3) == 0) Swirl(By(), FLinearColor(0.7f, 0.7f, 0.5f)); });
	if (B.Int(MCKey::WitherBoss::DATA_ID_INV) > 0) Times(3, [&](int32) { Swirl(B.P + V3(Bell(), Unit() * 3.3f * S, Bell()), FLinearColor(0.7f, 0.7f, 0.9f)); });
}

// ---- creatures ----
void Guardian(FBody& B)
{
	if (B.bWater && B.Int(MCKey::Guardian::DATA_ID_MOVING)) { const V3 L = LookBefore(B.E); Times(2, [&](int32) { Put(TEXT("bubble"), B.Any() - L * 1.5); }); }
	const int32 Prey = B.Int(MCKey::Guardian::DATA_ID_ATTACK_TARGET); if (!Prey) return; const bool bMe = Prey == B.C.EntityStore.PlayerEid; const FMCEntityRecord* T = bMe ? nullptr : B.C.EntityStore.Find(Prey); const float Full = B.E.TypeName.EndsWith(TEXT("elder_guardian")) ? 60 : 80; B.M.Count = FMath::Min(B.M.Count + 1, (int32)Full); if (!bMe && !T) return;
	const V3 From(B.P.X, B.Eye(), B.P.Z), To = bMe ? GMCPlayer.Bounds().GetCenter() : T->GetRenderPos() + V3(0, MCEntity_Box(*T).Y / 2, 0); const double Far = FVector::Dist(From, To); const V3 Way = (To - From).GetSafeNormal(); const float Charged = B.M.Count / Full; // bubbles along the beam, closer together the more it is charged
	for (double At = Unit(); At < Far; At += 1.8 - Charged + Unit() * (1.7 - Charged)) Put(TEXT("bubble"), From + Way * At);
}
void Phantom(FBody& B) // dust from the wing tips, in time with their beat
{
	const float Beat = -FMath::Cos(FMath::DegreesToRadians((B.E.Eid * 3 + B.M.Age) * 7.448451f)), Yaw = FMath::DegreesToRadians(B.E.GetRenderYaw()); const V3 Wing = V3(FMath::Cos(Yaw), 0, FMath::Sin(Yaw)) * B.W * 1.48, Up(0, (0.3f + Beat * 0.45f) * B.H * 2.5f, 0); Put(TEXT("mycelium"), B.P + Up + Wing); Put(TEXT("mycelium"), B.P + Up - Wing);
}
void Hopper(FBody& B, const TCHAR* Kind) { if (B.E.bOnGround && !B.M.bStood) Times((int32)(B.W * 32), [&](int32) { const float A = Unit() * UE_TWO_PI, Far = B.W * Range(0.5f, 1); Put(Kind, B.P + V3(FMath::Sin(A) * Far, 0, FMath::Cos(A) * Far)); }); B.M.bStood = B.E.bOnGround; } // slimes and their like, where they land
void Caster(FBody& B)
{
	static const FLinearColor Of[] = { FLinearColor(0, 0, 0), FLinearColor(0.7f, 0.7f, 0.8f), FLinearColor(0.4f, 0.3f, 0.35f), FLinearColor(0.7f, 0.5f, 0.2f), FLinearColor(0.3f, 0.3f, 0.8f), FLinearColor(0.1f, 0.1f, 0.2f) }; const int32 Spell = B.Int(MCKey::SpellcasterIllager::DATA_SPELL_CASTING_ID); if (Spell <= 0) return;
	const float A = B.BodyYaw() + FMath::Cos(B.M.Age * 0.6662f) * 0.25f, S = B.E.Scale(); for (const float Side : { 0.6f, -0.6f }) Swirl(B.P + V3(FMath::Cos(A) * Side, 1.8, FMath::Sin(A) * Side) * S, Of[FMath::Min(Spell, 5)]);
}
void Illusions(FBody& B) // its four doubles jump when it is hit and once a minute
{
	if (!(B.Int(MCKey::Entity::DATA_SHARED_FLAGS_ID) & 32)) return; if (!B.E.Illusions) B.E.Illusions = MakeShared<FMCIllusions>(); FMCIllusions& X = *B.E.Illusions; X.Ticks = FMath::Max(X.Ticks - 1, 0); const bool bJump = B.E.HurtTime == 1 || B.M.Age % 1200 == 0; if (!bJump && B.E.HurtTime != 9) return;
	X.Ticks = 3; Times(4, [&](int32 I) { X.Offsets[0][I] = X.Offsets[1][I]; X.Offsets[1][I] = bJump ? V3(Int(-6, 6) / 2.0, FMath::Max(0, Int(-4, 1)), Int(-6, 6) / 2.0) : None; });
	if (bJump) { Times(16, [&](int32) { Put(TEXT("cloud"), B.Any()); }); MCSoundManager::Play(TEXT("entity.illusioner.mirror_move"), MCSoundManager::SourceOf(TEXT("illusioner")), B.P, 1, 1); }
}
void Dog(FBody& B) // shakes itself dry
{
	if (B.Heard(8)) B.M.Shake = 0; if (B.Heard(56)) B.M.Shake = -1; if (B.E.Health() <= 0) return; const int32 X = FMath::FloorToInt32(B.P.X), Z = FMath::FloorToInt32(B.P.Z); auto Rain = [&](double Y) { return MCClimate::RainsOn(X, FMath::FloorToInt32(Y), Z); };
	if (B.bWater || Rain(B.P.Y) || Rain(B.P.Y + B.H)) { B.M.bSoaked = true; return; } if (B.M.Shake < 0) return; B.M.Shake += 0.05f; if (B.M.Shake >= 2.05f) { B.M.Shake = -1; B.M.bSoaked = false; return; }
	if (B.M.Shake > 0.4f) Times((int32)(FMath::Sin((B.M.Shake - 0.4f) * UE_PI) * 7), [&](int32) { Put(TEXT("splash"), B.P + V3(Swing(B.W / 2), 0.8, Swing(B.W / 2)), B.V); });
}
void Dolphin(FBody& B)
{
	if (!B.bWater || B.V.SizeSquared() <= 0.03) return; const float Yaw = FMath::DegreesToRadians(B.E.GetRenderYaw()), Back = Range(0.5f, 1.2f); const V3 Tail = B.P - LookBefore(B.E) * V3(Back, 1, Back), Side = V3(FMath::Cos(Yaw), 0, FMath::Sin(Yaw)) * 0.3; Times(4, [&](int32 I) { Put(TEXT("dolphin"), I & 1 ? Tail - Side : Tail + Side); });
}
void Breeze(FBody& B)
{
	enum { Stands = 0, Leaps = 6, Slides = 15, Shoots = 16, Inhales = 17 }; const int32 Pose = B.Int(MCKey::Entity::DATA_POSE); B.Watch(Pose); if (B.E.Vehicle) return; const uint32 In = MCMoteWorld::State(B.P), S = In ? In : Ground(B);
	if (Pose == Slides) Dirt(S, B.P, None, 20); else if (Pose == Stands || Pose == Shoots || Pose == Inhales) Dirt(S, B.P, None); else if (Pose == Leaps && B.M.PhaseAge < 5) Dirt(S, B.P + B.V + V3(0, 0.1, 0), None, 3);
}
void Panda(FBody& B)
{
	const float Yaw = B.BodyYaw(); if ((B.Int(MCKey::Panda::DATA_ID_FLAGS) & 2) && B.Int(MCKey::Panda::SNEEZE_COUNTER) >= 20) Put(TEXT("sneeze"), V3(B.P.X, B.Eye() - 0.1, B.P.Z) + V3(-FMath::Sin(Yaw), 0, FMath::Cos(Yaw)) * (B.W + 1) / 2, B.V * V3(1, 0, 1));
	const int32 Eats = B.Int(MCKey::Panda::EAT_COUNTER); if (Eats <= 0 || Eats % 5 || B.E.Equip[0].IsEmpty()) return; FMCMoteSpec S(TEXT("item")); S.ItemId = B.E.Equip[0].ItemId;
	const FQuat Body(FVector::YAxisVector, -Yaw), Head = FQuat(FVector::YAxisVector, -FMath::DegreesToRadians(B.E.Yaw)) * FQuat(FVector::XAxisVector, FMath::DegreesToRadians(B.E.Pitch));
	Times(6, [&](int32) { MCParticles::Add(S, V3(B.P.X, B.Eye() + 1, B.P.Z) + Body.RotateVector(V3(Swing(0.4f), Range(-0.9f, -0.3f), Range(0.8f, 1.2f))), Head.RotateVector(V3(Swing(0.05f), Range(0.1f, 0.2f), Swing(0.05f))) + V3(0, 0.05, 0)); });
}
void Ravager(FBody& B)
{
	if (B.Heard(39) && B.M.Count <= 0) B.M.Count = 40; if (B.M.Count <= 0) return; --B.M.Count; const float Yaw = B.BodyYaw(); if (Int(0, 5) == 0) Swirl(B.P + V3(-FMath::Sin(Yaw) * B.W + Swing(0.3f), B.H - 0.3, FMath::Cos(Yaw) * B.W + Swing(0.3f)), FLinearColor(0.498f, 0.514f, 0.573f)); // dazed
}
void Digger(FBody& B, bool bWarden) // the ground flies up where a warden comes and goes, and before a sniffer's nose
{
	enum { Emerges = 13, Digs = 14, SnifferDigs = 5 }; const int32 Now = B.Int(bWarden ? (int32)MCKey::Entity::DATA_POSE : (int32)MCKey::Sniffer::DATA_STATE); B.Watch(Now);
	if (bWarden) { if ((Now == Emerges || Now == Digs) && B.M.PhaseAge < 90) { const uint32 S = Ground(B); Times(30, [&](int32) { Dirt(S, B.P + V3(Swing(0.7f), 0, Swing(0.7f)), None); }); } return; }
	if (Now != SnifferDigs || B.M.PhaseAge <= 34 || B.M.PhaseAge >= 120) return; const V3 N = B.P + Ahead(B.E.GetRenderYaw(), B.E.GetRenderPitch()) * 2.25; const V3 At(FMath::Floor(N.X) + 0.5, FMath::Floor(B.P.Y + 0.2), FMath::Floor(N.Z) + 0.5); Dirt(MCMoteWorld::State(At - V3(0, 0.5, 0)), At - V3(0, 0.15, 0), None, 30);
}

using FTrail = void (*)(FBody&);
const TMap<FString, FTrail>& Trails()
{
	static const TMap<FString, FTrail> Of = [] {
		TMap<FString, FTrail> T; auto A = [&](const TCHAR* Names, FTrail F) { TArray<FString> N; FString(Names).ParseIntoArray(N, TEXT(" ")); for (const FString& X : N) T.Add(X, F); };
		A(TEXT("arrow"), [](FBody& B) { Arrow(B, false); }); A(TEXT("spectral_arrow"), [](FBody& B) { Arrow(B, true); });
		A(TEXT("fireball small_fireball wither_skull"), [](FBody& B) { Wake(B, 0.25f); Put(TEXT("smoke"), B.P + V3(0, 0.5, 0)); }); A(TEXT("dragon_fireball"), [](FBody& B) { Wake(B, 0.25f); Put(TEXT("dragon_breath"), B.P + V3(0, 0.5, 0)); }); A(TEXT("wind_charge breeze_wind_charge"), [](FBody& B) { Wake(B, 0.25f); });
		A(TEXT("firework_rocket"), [](FBody& B) { Put(TEXT("firework"), B.P, V3(Bell() * 0.05f, -B.V.Y / 2, Bell() * 0.05f)); }); A(TEXT("llama_spit"), [](FBody& B) { if (B.M.Age == 1) Times(7, [&](int32 I) { const double S = 0.4 + 0.1 * I; Put(TEXT("spit"), B.P, B.V * V3(S, 1, S)); }); });
		A(TEXT("shulker_bullet"), [](FBody& B) { Put(TEXT("end_rod"), B.P - B.V + V3(0, 0.15, 0)); }); A(TEXT("evoker_fangs"), Fangs); A(TEXT("eye_of_ender"), EnderEye); A(TEXT("area_effect_cloud"), Cloud);
		A(TEXT("ender_pearl"), [](FBody& B) { if (MCProjectileMotion_Hit(B.E.Eid)) Times(32, [&](int32) { Put(TEXT("portal"), B.P + V3(0, Unit() * 2, 0), V3(Bell(), 0, Bell())); }); });
		A(TEXT("tnt"), [](FBody& B) { B.M.Fuse = B.Int(MCKey::PrimedTnt::DATA_FUSE_ID, B.M.Fuse) - 1; if (B.M.Fuse > 0) Put(TEXT("smoke"), B.P + V3(0, 0.5, 0)); }); A(TEXT("tnt_minecart"), [](FBody& B) { if (B.Heard(70)) B.M.Fuse = 80; if (B.M.Fuse > 0) { --B.M.Fuse; Put(TEXT("smoke"), B.P + V3(0, 0.5, 0)); } });
		A(TEXT("furnace_minecart"), [](FBody& B) { if (B.Int(MCKey::MinecartFurnace::DATA_ID_FUEL) && Int(0, 3) == 0) Put(TEXT("large_smoke"), B.P + V3(0, 0.8, 0)); });
		A(TEXT("ominous_item_spawner"), [](FBody& B) { if (FMCEnvironment::Get().GetGameTime() % 5 == 0) Times(Int(1, 3), [&](int32) { Put(TEXT("ominous_spawning"), B.P, V3(Bell(), Bell(), Bell()) * 0.4 * UE_SQRT_2); }); });
		A(TEXT("ender_dragon"), Dragon); A(TEXT("wither"), Wither); A(TEXT("guardian elder_guardian"), Guardian); A(TEXT("phantom"), Phantom); A(TEXT("wolf"), Dog); A(TEXT("dolphin"), Dolphin); A(TEXT("breeze"), Breeze); A(TEXT("panda"), Panda); A(TEXT("ravager"), Ravager);
		A(TEXT("blaze"), [](FBody& B) { Times(2, [&](int32) { Put(TEXT("large_smoke"), B.Any()); }); }); A(TEXT("glow_squid"), [](FBody& B) { Put(TEXT("glow"), B.Any(1.2f)); }); A(TEXT("bee"), [](FBody& B) { if ((B.Int(MCKey::Bee::DATA_FLAGS_ID) & 8) && Unit() < 0.05f) Times(Int(1, 2), [&](int32) { Put(TEXT("falling_nectar"), B.P + V3(Swing(0.3f), B.H / 2, Swing(0.3f))); }); });
		A(TEXT("enderman"), [](FBody& B) { Times(2, [&](int32) { Put(TEXT("portal"), B.Any() - V3(0, 0.25, 0), V3(Swing(1), -Unit(), Swing(1))); }); }); A(TEXT("endermite"), [](FBody& B) { Times(2, [&](int32) { Put(TEXT("portal"), B.Any(), V3(Swing(1), -Unit(), Swing(1))); }); });
		A(TEXT("slime"), [](FBody& B) { Hopper(B, TEXT("item_slime")); }); A(TEXT("magma_cube"), [](FBody& B) { Hopper(B, TEXT("flame")); }); A(TEXT("sulfur_cube"), [](FBody& B) { Hopper(B, TEXT("sulfur_cube_goo")); }); A(TEXT("evoker"), Caster); A(TEXT("illusioner"), [](FBody& B) { Illusions(B); Caster(B); });
		A(TEXT("warden"), [](FBody& B) { Digger(B, true); }); A(TEXT("sniffer"), [](FBody& B) { Digger(B, false); }); return T; }();
	return Of;
}
}

void MCEntityTrails::Tick(const FMCEntityRecord& E, const FString& Type, const FVector2f& Size, bool bSprints, UMCConnection& C, FMCTrailMemory& M)
{
	const FMCEntityFluid F = MCEntity_Fluid(E); const V3 P = E.GetRenderPos(); if (!M.Age++) { M.Was = P; M.bWet = F.bInWater; } FBody B{ E, C, M, P, M.Was, E.Delta, Size.X, Size.Y, F.bInWater, F.bUnderWater, F.SurfaceY }; M.Was = P;
	if (bSprints) Dirt(MCMoteWorld::State(P - V3(0, 0.2, 0)), P + V3(Swing(B.W / 2), 0.1, Swing(B.W / 2)), V3(-4 * B.V.X, 1.5, -4 * B.V.Z)); if (F.bInWater && !M.bWet && Type != TEXT("area_effect_cloud")) Plunge(B); M.bWet = F.bInWater;
	if (const FTrail* T = Trails().Find(Type)) (*T)(B); else if (Type.EndsWith(TEXT("boat")) || Type.EndsWith(TEXT("raft"))) Boat(B); if (E.IsLiving()) Effects(E, P, Size);
}
void MCEntityTrails::Effects(const FMCEntityRecord& E, const FVector& P, const FVector2f& Size)
{
	const FMCMetaValue* Kinds = E.Metadata.Find(MCKey::LivingEntity::DATA_EFFECT_PARTICLES); if (!Kinds || !Kinds->Particles || !Kinds->Particles->Num()) return; auto Set = [&](int32 Key, int32 Bits) { const FMCMetaValue* V = E.Metadata.Find(Key); return V && (V->IntVal & Bits); };
	const int32 Rare = (Set(MCKey::Entity::DATA_SHARED_FLAGS_ID, 32) ? 15 : 4) * (Set(MCKey::LivingEntity::DATA_EFFECT_AMBIENCE_ID, -1) ? 5 : 1); if (Int(1, Rare) == 1) MCParticles::Add((*Kinds->Particles)[Int(0, Kinds->Particles->Num() - 1)], P + V3(Swing(Size.X / 2), Range(0, Size.Y), Swing(Size.X / 2)), V3::OneVector); // fewer when it is invisible or the effect comes from a beacon
}
void MCEntityTrails::OwnTick(UMCConnection& C) { if (GMCPlayer.bSpectator) return; const FBox3d B = GMCPlayer.Bounds(); Effects(C.Self, GMCPlayer.Pos, FVector2f(B.GetSize().X, B.GetSize().Y)); }
void MCEntityTrails::Crumbs(const FVector& Feet, float Eye, float Yaw, float Pitch, int32 ItemId, int32 Count)
{
	if (ItemId <= 0) return; FMCMoteSpec S(TEXT("item")); S.ItemId = ItemId; const FQuat Look = FQuat(FVector::YAxisVector, -FMath::DegreesToRadians(Yaw)) * FQuat(FVector::XAxisVector, FMath::DegreesToRadians(Pitch));
	while (Count-- > 0) MCParticles::Add(S, Feet + V3(0, Eye, 0) + Look.RotateVector(V3(Swing(0.15f), Range(-0.9f, -0.3f), 0.6)), Look.RotateVector(V3(Swing(0.05f), Range(0.1f, 0.2f), 0)) + V3(0, 0.05, 0));
}
void MCEntityTrails::OwnCrumbs(int32 ItemId, int32 Count) { Crumbs(GMCPlayer.Pos, GMCPlayer.CamEye, GMCPlayer.YRot, GMCPlayer.XRot, ItemId, Count); }
