// Q92: spawner display mob. The spin state is BaseSpawner.clientTick / TrialSpawner.tickClient verbatim;
// Emit ticks one FMCLivingVisual per type with a fresh display record and hands the SpawnerRenderer pose
// stack (SpawnerRenderer.java:58-63) to FMCLivingVisual::EmitTo as the outer pose (P = Sp * the entity's
// own LivingEntityRenderer pose stack; Java PoseStack multiplies on the right). EmitTo draws the same
// body, overlay layers and gear as the world render, keyed "mob/<texture>" with "|t" when translucent.
#include "World/MCSpinningMob.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityRender.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCModelDraw.h"
#include "Net/MCBuffer.h"

void MCSpinningMob_Tick(FMCSpinningMobSpin& St, bool bTrial, bool bNearPlayer, bool bHasDisplayMob,
	int64 GameTime, int64 NextMobSpawnsAt, double SpinningMobSpeed)
{
	if (bTrial) // TrialSpawner.tickClient (TrialSpawner.java:250-257); the particle/sound halves live in MCAmbientParticles.cpp:410-417
	{
		if (!bHasDisplayMob) return; // :253 state.hasSpinningMob() = spinningMobSpeed >= 0 (TrialSpawnerState.java:235-237)
		const double Delay = (double)FMath::Max<int64>(0LL, NextMobSpawnsAt - GameTime); // :254 Math.max(0L, nextMobSpawnsAt - getGameTime())
		St.OSpin = St.Spin; // :255
		St.Spin = FMath::Fmod(St.Spin + SpinningMobSpeed / (Delay + 200.0), 360.0); // :256 double / double, % 360.0
	}
	else // BaseSpawner.clientTick (BaseSpawner.java:75-92); the smoke/flame particles live in MCAmbientParticles.cpp:405-408
	{
		if (!bNearPlayer) { St.OSpin = St.Spin; return; } // :76-77 !isNearPlayer: oSpin = spin only
		if (!bHasDisplayMob) return; // :78 else if (this.displayEntity != null)
		if (St.SpawnDelay > 0) --St.SpawnDelay; // :85-87 if (spawnDelay > 0) spawnDelay--
		St.OSpin = St.Spin; // :89
		St.Spin = FMath::Fmod(St.Spin + (double)(1000.0f / (float)(St.SpawnDelay + 200)), 360.0); // :90 1000.0F / (spawnDelay + 200.0F) is float division, % 360.0
	}
}

bool MCSpinningMob_Emit(const FNbtTag& SpawnerNbt, bool bTrial, double Spin, double OSpin, float Partial,
	const FVector2D& Light, FMCItemMeshes& Out)
{
	// SpawnData / spawn_data -> entity -> id (BaseSpawner.java:40 SPAWN_DATA_TAG, :238-241;
	// TrialSpawnerStateData.java:42 TAG_SPAWN_DATA, :244-249). No id string -> no display entity.
	const FNbtTag* SD = SpawnerNbt.Find(bTrial ? TEXT("spawn_data") : TEXT("SpawnData"));
	const FNbtTag* E = SD ? SD->Find(TEXT("entity")) : nullptr;
	const FNbtTag* Id = E ? E->Find(TEXT("id")) : nullptr;
	if (!Id || Id->Str.IsEmpty()) return false;
	// One FMCLivingVisual per type (MCEntityRender.h:23), ticked with a hand-made record like
	// AMCEntityActor does (MCEntityActor.cpp:374 make, :458 tick). Create strips the namespace and
	// returns null when the type has no exported living model.
	static TMap<FString, TUniquePtr<FMCLivingVisual>> GVisuals;
	TUniquePtr<FMCLivingVisual>& V = GVisuals.FindOrAdd(Id->Str);
	if (!V) V = FMCLivingVisual::Create(Id->Str);
	if (!V) return false;
	FMCEntityRecord R; // a fresh display entity: id -1 (BaseSpawner.java:36-38 SET_DISPLAY_ENTITY_ID), no synched data
	R.Eid = -1; R.TypeName = Id->Str;
	V->Tick(R);
	// TrialSpawnerRenderer.java:56-60: scale = 0.53125F, divided by max(getBbWidth, getBbHeight) above 1.
	const FVector2f Box = MCEntity_Box(R); // MCBabyDims.cpp:168: width, height with the scale attribute applied
	float Scale = 0.53125f; const float MaxLen = FMath::Max(Box.X, Box.Y); if (MaxLen > 1.0f) Scale /= MaxLen;
	// TrialSpawnerRenderer.java:55: state.spin = (float)Mth.lerp(partialTicks, oSpin, spin) * 10.0F
	const float SpinDeg = (float)(OSpin + (double)Partial * (Spin - OSpin)) * 10.0f;
	// SpawnerRenderer.java:58-63: translate(0.5, 0.4, 0.5), rotateDegrees(Y, spin), translate(0, -0.2, 0),
	// rotateDegrees(X, -30), scale(s, s, s). EmitTo premultiplies P = Sp * the entity's own pose stack inside.
	FMCPose Sp; Sp.Translate(0.5, 0.4, 0.5); Sp.Deg(YP, SpinDeg); Sp.Translate(0.0, -0.2, 0.0); Sp.Deg(XP, -30.0); Sp.Scale(Scale, Scale, Scale);
	return V->EmitTo(Sp, Partial, Light, Out);
}